/* Memory cards, emulated at the BIOS level.
 *
 * Each slot is a standard 128 KB raw card image (the ".mcd" format other
 * emulators use), kept in the saves folder as card1.mcd / card2.mcd and written
 * back after every change. Both are always inserted: a blank formatted card is created
 * where the file is missing. (One that isn't a card image is left alone, its slot empty.)
 * Project Phantasma has cards of its own, but slot 2 can hold one of Armored Core's instead
 * (settings, General), for its LOAD menus to take a pilot over from. That one can't be written
 * to. Both games can run at the same time, so every access first takes over what another
 * program has written to the file since.
 *
 * Two interfaces are covered:
 *  - libcard's low-level calls (_card_info, _card_load, _card_read, _card_write),
 *    which finish asynchronously with SwCARD events;
 *  - the BIOS file system on "bu00:" / "bu10:" (open, read, write, lseek,
 *    close, firstfile, nextfile, erase, rename, format).
 *
 * Card layout: 16 blocks of 8 KB = 64 frames of 128 bytes each. Block 0 holds
 * the header (frame 0, "MC"), the directory (frames 1-15, one per block 1-15)
 * and the broken-sector list (frames 16-35). Each frame ends with an XOR
 * checksum of its first 127 bytes. */
#include "hw.h"
#include "state.h"

#include <SDL3/SDL.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define make_dir(d) _mkdir(d)
#else
#include <sys/stat.h>
#define make_dir(d) mkdir(d, 0777)
#endif

#define CARD_SIZE (128 * 1024)
#define FRAME 128
#define BLOCK (8 * 1024)

/* SwCARD event class and specs */
#define SWCARD 0xF4000001u
#define EV_IOE 0x0004u
#define EV_ERROR 0x8000u
#define EV_TIMEOUT 0x0100u
#define EV_NEW 0x2000u

void bios_post_event(uint32_t cls, uint32_t spec, int delay_frames);

static uint8_t card[2][CARD_SIZE];
static int present[2];
static char card_path[2][1024];
static SDL_Time card_time[2];            /* the file's, when we last read or wrote it */
static char own_dir[900], import_dir[900];   /* import_dir: the earlier game's ("": none) */
static int slot2_want, slot2_have;       /* what slot 2 should hold and holds: 0 its own, 1, 2 the earlier game's */

/* ---- image handling ------------------------------------------------------------- */

static void frame_checksum(uint8_t *f) {
    uint8_t x = 0;
    for (int i = 0; i < FRAME - 1; i++) x ^= f[i];
    f[FRAME - 1] = x;
}

static void format_card(uint8_t *c) {
    memset(c, 0, CARD_SIZE);
    c[0] = 'M'; c[1] = 'C';
    frame_checksum(c);
    for (int i = 1; i < 16; i++) {                 /* directory: all free */
        uint8_t *f = c + i * FRAME;
        f[0] = 0xA0;
        f[8] = 0xFF; f[9] = 0xFF;
        frame_checksum(f);
    }
    for (int i = 16; i < 36; i++) {                /* broken sector list: none */
        uint8_t *f = c + i * FRAME;
        memset(f, 0xFF, 4);
        f[8] = 0xFF; f[9] = 0xFF;
        frame_checksum(f);
    }
    memcpy(c + 63 * FRAME, c, FRAME);              /* write-test frame mirrors the header */
}

static SDL_Time file_time(int slot) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(card_path[slot], &info) ? info.modify_time : 0;
}

/* Read the card again if its file has changed. A file that is being written just now is short
 * for a moment; one that stays so (or is gone) leaves our copy as it is. */
static void refresh(int slot) {
    static uint8_t now[CARD_SIZE];
    if (!present[slot]) return;
    for (int tries = 0; tries < 20; tries++) {
        SDL_Time t = file_time(slot);
        if (!t || t == card_time[slot]) return;
        FILE *f = fopen(card_path[slot], "rb");
        size_t n = f ? fread(now, 1, CARD_SIZE, f) : 0;
        if (f) fclose(f);
        if (n == CARD_SIZE && t == file_time(slot)) {
            memcpy(card[slot], now, CARD_SIZE);
            card_time[slot] = t;
            fprintf(stderr, "[card] slot %d: changed by another program, read again\n", slot + 1);
            return;
        }
        SDL_Delay(5);
    }
}

static int read_only(int slot) { return slot == 1 && slot2_have; }

static void save_card(int slot) {
    if (read_only(slot)) return;                   /* (nothing gets here: every change is refused before) */
    FILE *f = fopen(card_path[slot], "wb");
    if (!f) { fprintf(stderr, "[card] can't write %s\n", card_path[slot]); return; }
    fwrite(card[slot], 1, CARD_SIZE, f);
    fclose(f);
    card_time[slot] = file_time(slot);
}

/* Make sure the saves folder exists before the first write. */
static void ensure_dir(const char *path) {
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash) return;
    *slash = 0;
    make_dir(dir);
}

static void card_changed(int slot) {
    ensure_dir(card_path[slot]);
    save_card(slot);
}

/* Put the card of card_path into the slot. */
static void insert_card(int s) {
    FILE *f = fopen(card_path[s], "rb");
    present[s] = 0;
    if (f) {
        present[s] = fread(card[s], 1, CARD_SIZE, f) == CARD_SIZE;
        fclose(f);
        card_time[s] = file_time(s);
        if (!present[s]) fprintf(stderr, "[card] %s is not a 128 KB card image; slot %d left empty\n", card_path[s], s + 1);
    } else if (read_only(s)) {
        fprintf(stderr, "[card] no %s; slot %d left empty\n", card_path[s], s + 1);
    } else {
        format_card(card[s]);
        present[s] = 1;
        card_changed(s);
    }
    if (present[s]) fprintf(stderr, "[card] slot %d: %s%s\n", s + 1, card_path[s], read_only(s) ? " (read only)" : "");
}

static void copy_own_saves(void);

/* ---- backups ----------------------------------------------------------------------
 * Before a game starts, each of its cards that has a save on it is copied to
 * <dir>/Backups/card1 2026-12-28 01-20-05.mcd, unless the newest copy is the same. The
 * last KEEP of each card stay. To go back to one: copy it over card1.mcd. */
#define KEEP 10

static int read_file(const char *path, uint8_t *to) {
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(to, 1, CARD_SIZE, f) : 0;
    if (f) fclose(f);
    return n == CARD_SIZE;
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

void memcard_backup(const char *dir) {
    static uint8_t now[CARD_SIZE], old[CARD_SIZE];
    char path[1200], folder[1000], pattern[40];
    snprintf(folder, sizeof folder, "%s/Backups", dir);
    for (int s = 0; s < 2; s++) {
        snprintf(path, sizeof path, "%s/card%d.mcd", dir, s + 1);
        if (!read_file(path, now) || now[0] != 'M' || now[1] != 'C') continue;
        int saves = 0;
        for (int b = 1; b < 16; b++) if (now[b * FRAME] == 0x51) saves++;
        if (!saves) continue;   /* an empty card never pushes a good copy out */
        make_dir(folder);
        /* the names sort by date (year first) */
        snprintf(pattern, sizeof pattern, "card%d \?\?\?\?-\?\?-\?\? \?\?-\?\?-\?\?.mcd", s + 1);
        int n = 0;
        char **names = SDL_GlobDirectory(folder, pattern, 0, &n);
        if (names && n > 1) SDL_qsort(names, (size_t)n, sizeof *names, by_name);
        if (names && n) {
            snprintf(path, sizeof path, "%s/%s", folder, names[n - 1]);
            if (read_file(path, old) && !memcmp(old, now, CARD_SIZE)) { SDL_free(names); continue; }
        }
        SDL_Time t = 0;
        SDL_DateTime d;
        SDL_zero(d);
        SDL_GetCurrentTime(&t);
        SDL_TimeToDateTime(t, &d, true);
        snprintf(path, sizeof path, "%s/card%d %04d-%02d-%02d %02d-%02d-%02d.mcd", folder, s + 1, d.year, d.month, d.day, d.hour, d.minute, d.second);
        FILE *f = fopen(path, "wb");
        int ok = f && fwrite(now, 1, CARD_SIZE, f) == CARD_SIZE;
        if (f && fclose(f)) ok = 0;
        if (!ok) {
            fprintf(stderr, "[card] can't write the backup %s\n", path);
            if (f) SDL_RemovePath(path);
        } else {
            fprintf(stderr, "[card] backup: %s\n", path);
            for (int i = 0; names && i < n - (KEEP - 1); i++) {
                snprintf(path, sizeof path, "%s/%s", folder, names[i]);
                SDL_RemovePath(path);
            }
        }
        SDL_free(names);
    }
}

void memcard_init(const char *dir, const char *import) {
    snprintf(own_dir, sizeof own_dir, "%s", dir);
    snprintf(import_dir, sizeof import_dir, "%s", import ? import : "");
    for (int s = 0; s < 2; s++) snprintf(card_path[s], sizeof card_path[s], "%s/card%d.mcd", dir, s + 1);
    int fresh = !file_time(0) && !file_time(1);
    for (int s = 0; s < 2; s++) insert_card(s);
    if (fresh && import_dir[0]) copy_own_saves();
}

/* ---- directory helpers ------------------------------------------------------------ */

static uint8_t *dir_frame(int slot, int block) { return card[slot] + block * FRAME; }
static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static void wr16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static int find_file(int slot, const char *name) {
    for (int b = 1; b < 16; b++) {
        uint8_t *f = dir_frame(slot, b);
        if (f[0] == 0x51 && strncmp((const char *)f + 0x0A, name, 20) == 0) return b;
    }
    return -1;
}

static int free_blocks(int slot) {
    int n = 0;
    for (int b = 1; b < 16; b++) if ((dir_frame(slot, b)[0] & 0xF0) == 0xA0) n++;
    return n;
}

/* Allocate a chain of n blocks for a new file. Returns the first block or -1. */
static int create_file(int slot, const char *name, int nblocks) {
    if (nblocks < 1 || free_blocks(slot) < nblocks) return -1;
    int chain[15], k = 0;
    for (int b = 1; b < 16 && k < nblocks; b++)
        if ((dir_frame(slot, b)[0] & 0xF0) == 0xA0) chain[k++] = b;
    for (int i = 0; i < nblocks; i++) {
        uint8_t *f = dir_frame(slot, chain[i]);
        memset(f, 0, FRAME);
        f[0] = i == 0 ? 0x51 : (i == nblocks - 1 ? 0x53 : 0x52);
        if (i == 0) {
            wr32(f + 4, (uint32_t)nblocks * BLOCK);
            strncpy((char *)f + 0x0A, name, 20);
        }
        wr16(f + 8, i == nblocks - 1 ? 0xFFFF : (uint16_t)(chain[i + 1] - 1));
        frame_checksum(f);
    }
    memset(card[slot] + chain[0] * BLOCK, 0, (size_t)nblocks * BLOCK);
    card_changed(slot);
    return chain[0];
}

static void delete_file(int slot, int first) {
    for (int b = first, guard = 0; b >= 1 && b < 16 && guard < 15; guard++) {
        uint8_t *f = dir_frame(slot, b);
        uint16_t next = rd16(f + 8);
        f[0] = (uint8_t)(0xA0 | (f[0] & 0x0F));
        frame_checksum(f);
        b = next == 0xFFFF ? -1 : next + 1;
    }
    card_changed(slot);
}

/* Byte offset in the card image of file offset `pos`, following the block chain. */
static long file_offset(int slot, int first, uint32_t pos) {
    int b = first;
    for (uint32_t skip = pos / BLOCK; skip; skip--) {
        uint16_t next = rd16(dir_frame(slot, b) + 8);
        if (next == 0xFFFF) return -1;
        b = next + 1;
    }
    return (long)b * BLOCK + (long)(pos % BLOCK);
}

/* The game has no cards yet: take its saves over from the earlier game's, where it kept them
 * before it had its own. The originals stay. Into slot 1, or slot 2 if 1 has no room or a save
 * of the same name (one from each of the two cards). */
static void copy_own_saves(void) {
    static uint8_t from[CARD_SIZE];
    char own[24], path[1024];
    snprintf(own, sizeof own, "BA%s", GI->volume);
    for (int c = 1; c <= 2; c++) {
        snprintf(path, sizeof path, "%s/card%d.mcd", import_dir, c);
        FILE *f = fopen(path, "rb");
        size_t n = f ? fread(from, 1, CARD_SIZE, f) : 0;
        if (f) fclose(f);
        if (n != CARD_SIZE) continue;
        for (int b = 1; b < 16; b++) {
            const uint8_t *d = from + b * FRAME;
            char name[21] = {0};
            memcpy(name, d + 0x0A, 20);
            if (d[0] != 0x51 || strncmp(name, own, strlen(own))) continue;
            int blocks = (int)((rd32(d + 4) + BLOCK - 1) / BLOCK), to = -1, slot = 0;
            for (; slot < 2; slot++)
                if (present[slot] && find_file(slot, name) < 0 && (to = create_file(slot, name, blocks)) > 0) break;
            if (to < 1) { fprintf(stderr, "[card] no room to copy %s from %s\n", name, path); continue; }
            for (int i = 0, at = b; i < blocks && at >= 1 && at < 16; i++) {
                long off = file_offset(slot, to, (uint32_t)i * BLOCK);
                if (off < 0) break;
                memcpy(card[slot] + off, from + at * BLOCK, BLOCK);
                at = rd16(from + at * FRAME + 8) + 1;   /* (FFFF: the last one) */
            }
            card_changed(slot);
            fprintf(stderr, "[card] copied %s from %s to slot %d\n", name, path, slot + 1);
        }
    }
}

/* ---- carrying a pilot over ----------------------------------------------------------
 * Project Phantasma loads Armored Core's saves, and Master of Arena those of both, when they
 * are on the card in the console (it then saves them as its own). Each game has cards of its
 * own here, so the settings list what is on the earlier games' cards and copy a save over. */
static struct { char title[32], volume[16], dir[900]; } earlier[2];
static int n_earlier;
static struct { int game, card, block; } found[32];
static uint8_t other[2][2][CARD_SIZE];   /* the earlier games' cards */

void memcard_earlier(const char *title, const char *volume, const char *dir) {
    if (n_earlier == 2) return;
    snprintf(earlier[n_earlier].title, sizeof earlier[0].title, "%s", title);
    snprintf(earlier[n_earlier].volume, sizeof earlier[0].volume, "BA%s", volume);
    snprintf(earlier[n_earlier++].dir, sizeof earlier[0].dir, "%s", dir);
}
int memcard_has_earlier(void) { return n_earlier; }

/* A save's title: Shift-JIS, letters and digits in their wide form. */
static void plain_title(const uint8_t *t, char *out, size_t size) {
    size_t n = 0;
    for (int i = 0; i + 1 < 64 && t[i] && n + 1 < size; ) {
        int a = t[i], b = t[i + 1], c = '?';
        if (a < 0x80) { c = a; i++; }
        else {
            if (a == 0x82 && b >= 0x4F && b <= 0x58) c = '0' + b - 0x4F;
            else if (a == 0x82 && b >= 0x60 && b <= 0x79) c = 'A' + b - 0x60;
            else if (a == 0x82 && b >= 0x81 && b <= 0x9A) c = 'a' + b - 0x81;
            else if (a == 0x81 && b == 0x40) c = ' ';
            i += 2;
        }
        if (c == ' ' && (!n || out[n - 1] == ' ')) continue;
        out[n++] = (char)c;
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

/* The next block of a save on card c, or 0. */
static int next_block(const uint8_t *c, int b) {
    int n = rd16(c + b * FRAME + 8) + 1;
    return n >= 1 && n < 16 ? n : 0;
}

/* Is it on one of our cards? 0 no, 1 the same, 2 one of that name with other contents. */
static int carried(const uint8_t *c, int block, int *slot, int *at) {
    char name[21] = {0};
    memcpy(name, c + block * FRAME + 0x0A, 20);
    for (*slot = 0; *slot < 2; ++*slot) {
        if (!present[*slot] || read_only(*slot) || (*at = find_file(*slot, name)) < 0) continue;
        for (int a = block, b = *at; ; a = next_block(c, a), b = next_block(card[*slot], b)) {
            if (!a && !b) return 1;
            if (!a || !b || memcmp(c + a * BLOCK, card[*slot] + b * BLOCK, BLOCK)) return 2;
        }
    }
    return 0;
}

int memcard_pilots(MemcardPilot *out, int max) {
    int n = 0;
    for (int s = 0; s < 2; s++) refresh(s);
    for (int g = 0; g < n_earlier; g++)
        for (int k = 0; k < 2; k++) {
            char path[1000];
            uint8_t *c = other[g][k];
            snprintf(path, sizeof path, "%s/card%d.mcd", earlier[g].dir, k + 1);
            if (!read_file(path, c) || c[0] != 'M' || c[1] != 'C') continue;
            for (int b = 1; b < 16 && n < max && n < 32; b++) {
                const uint8_t *d = c + b * FRAME;
                if (d[0] != 0x51 || strncmp((const char *)d + 0x0A, earlier[g].volume, strlen(earlier[g].volume))) continue;
                MemcardPilot *p = &out[n];
                char title[70];
                int slot, at;
                memset(p, 0, sizeof *p);
                snprintf(p->game, sizeof p->game, "%s", earlier[g].title);
                plain_title(c + b * BLOCK + 4, title, sizeof title);
                const char *s = strstr(title, "SORTY");
                p->sorties = s ? atoi(s + 5) : -1;
                snprintf(p->name, sizeof p->name, "%s", s ? "" : title);
                p->letter = (char)d[0x0A + strlen(earlier[g].volume)];
                p->card = k + 1;
                p->here = carried(c, b, &slot, &at);
                found[n].game = g; found[n].card = k; found[n].block = b;
                n++;
            }
        }
    return n;
}

/* Copy save i of the last memcard_pilots to this game's cards (or, with bring 0, take that copy
 * off again). Returns the slot it is in, 0 when there is no room, -1 when not now. */
int memcard_carry(int i, int bring) {
    if (memcard_open_files() || i < 0 || i >= 32) return -1;
    const uint8_t *c = other[found[i].game][found[i].card];
    int block = found[i].block, slot, at, blocks = 0;
    for (int s = 0; s < 2; s++) refresh(s);
    int here = carried(c, block, &slot, &at);
    if (here == 1 && bring) return slot + 1;
    if (here) { delete_file(slot, at); }
    if (!bring) return 1;
    char name[21] = {0};
    memcpy(name, c + block * FRAME + 0x0A, 20);
    for (int b = block; b && blocks < 15; b = next_block(c, b)) blocks++;
    for (slot = 0; slot < 2; slot++) {
        if (!present[slot] || read_only(slot) || (at = create_file(slot, name, blocks)) < 1) continue;
        for (int a = block, b = at; a && b; a = next_block(c, a), b = next_block(card[slot], b))
            memcpy(card[slot] + b * BLOCK, c + a * BLOCK, BLOCK);
        card_changed(slot);
        fprintf(stderr, "[card] %s of %s copied to slot %d\n", name, earlier[found[i].game].title, slot + 1);
        return slot + 1;
    }
    return 0;
}

/* ---- device names ---------------------------------------------------------------- */

/* "bu00:NAME" -> slot 0, "bu10:NAME" -> slot 1. Returns the slot or -1. */
static int parse_dev(const char *path, const char **name) {
    if (strncmp(path, "bu", 2) != 0 || !path[2] || !path[3] || path[4] != ':') return -1;
    int slot = path[2] == '1' ? 1 : 0;
    *name = path + 5;
    return slot;
}

int memcard_is_device(const char *path) { const char *n; return parse_dev(path, &n) >= 0; }

/* ---- file handles ---------------------------------------------------------------- */

#define MAX_FD 8
#define FD_BASE 2
typedef struct { int used, slot, first, async; uint32_t pos, size; } Handle;
static Handle fds[MAX_FD];

static Handle *get_fd(uint32_t fd) {
    if (fd < FD_BASE || fd >= FD_BASE + MAX_FD || !fds[fd - FD_BASE].used) return NULL;
    return &fds[fd - FD_BASE];
}

/* What slot 2 holds. The change is made at the next access, but not while a file of the old
 * card is open: the game may be in the middle of saving. */
void memcard_slot2(int which) { slot2_want = import_dir[0] ? which : 0; }
int memcard_slot2_now(void) { return slot2_want; }

static int unlisted;                     /* slot 2's card was changed and its files not listed since */

static void swap_card(void) {
    if (slot2_want == slot2_have) return;
    for (int i = 0; i < MAX_FD; i++) if (fds[i].used && fds[i].slot == 1) return;
    slot2_have = slot2_want;
    snprintf(card_path[1], sizeof card_path[1], "%s/card%d.mcd", slot2_have ? import_dir : own_dir, slot2_have ? slot2_have : 2);
    insert_card(1);
    unlisted = 1;
}

int32_t memcard_open(const char *path, uint32_t mode) {
    const char *name;
    int slot = parse_dev(path, &name);
    swap_card();
    if (slot < 0 || !present[slot]) return -1;
    if (slot == 1 && unlisted) return -1;    /* the list on screen is still the old card's */
    refresh(slot);
    int first = find_file(slot, name);
    if (mode & 0x200) { /* O_CREAT: block count in the upper 16 bits */
        if (first >= 0 || read_only(slot)) return -1;
        int blocks = (int)(mode >> 16);
        if (blocks < 1) blocks = 1;
        first = create_file(slot, name, blocks);
    }
    if (first < 0) return -1;
    for (int i = 0; i < MAX_FD; i++) {
        if (fds[i].used) continue;
        fds[i] = (Handle){1, slot, first, (mode & 0x8000) != 0, 0, rd32(dir_frame(slot, first) + 4)};
        return FD_BASE + i;
    }
    return -1;
}

int32_t memcard_rw(uint32_t fd, uint32_t buf, uint32_t len, int write) {
    Handle *h = get_fd(fd);
    if (!h) return -1;
    if (write && read_only(h->slot)) {
        if (h->async) bios_post_event(SWCARD, EV_ERROR, 1);
        return -1;
    }
    refresh(h->slot);
    if (h->pos + len > h->size) len = h->pos < h->size ? h->size - h->pos : 0;
    for (uint32_t i = 0; i < len; i++) {
        long off = file_offset(h->slot, h->first, h->pos + i);
        if (off < 0) { len = i; break; }
        if (write) card[h->slot][off] = (uint8_t)mem_r8(buf + i);
        else mem_w8(buf + i, card[h->slot][off]);
    }
    h->pos += len;
    if (write && len) card_changed(h->slot);
    if (h->async) bios_post_event(SWCARD, EV_IOE, 1);
    return (int32_t)len;
}

int32_t memcard_lseek(uint32_t fd, int32_t off, uint32_t whence) {
    Handle *h = get_fd(fd);
    if (!h) return -1;
    int64_t p = whence == 0 ? off : (whence == 1 ? (int64_t)h->pos + off : (int64_t)h->size + off);
    if (p < 0) return -1;
    h->pos = (uint32_t)p;
    return (int32_t)p;
}

int32_t memcard_close(uint32_t fd) {
    Handle *h = get_fd(fd);
    if (!h) return -1;
    h->used = 0;
    return (int32_t)fd;
}

/* firstfile/nextfile: wildcard match ('?' one char, '*' rest) against the directory. */
static int search_slot, search_next;
static char search_pat[32];

static int match(const char *pat, const char *name) {
    for (; *pat; pat++, name++) {
        if (*pat == '*') return 1;
        if (!*name) return 0;
        if (*pat != '?' && *pat != *name) return 0;
    }
    return *name == 0;
}

static uint32_t search(uint32_t dirent) {
    for (int b = search_next; b < 16; b++) {
        uint8_t *f = dir_frame(search_slot, b);
        char name[21] = {0};
        memcpy(name, f + 0x0A, 20);
        if (f[0] != 0x51 || !match(search_pat, name)) continue;
        search_next = b + 1;
        /* struct DIRENTRY { char name[20]; long attr; long size; DIRENTRY *next; long head; char system[4]; } */
        for (int i = 0; i < 20; i++) mem_w8(dirent + i, (uint8_t)name[i]);
        mem_w32(dirent + 20, f[0]);
        mem_w32(dirent + 24, rd32(f + 4));
        mem_w32(dirent + 28, 0);
        mem_w32(dirent + 32, (uint32_t)b);
        mem_w32(dirent + 36, 0);
        return dirent;
    }
    return 0;
}

uint32_t memcard_firstfile(const char *path, uint32_t dirent) {
    const char *name;
    int slot = parse_dev(path, &name);
    swap_card();
    if (slot < 0 || !present[slot]) return 0;
    refresh(slot);
    if (slot == 1) unlisted = 0;
    search_slot = slot; search_next = 1;
    snprintf(search_pat, sizeof search_pat, "%s", *name ? name : "*");
    return search(dirent);
}

uint32_t memcard_nextfile(uint32_t dirent) { return search(dirent); }

int memcard_erase(const char *path) {
    const char *name;
    int slot = parse_dev(path, &name);
    swap_card();
    if (slot < 0 || !present[slot] || read_only(slot)) return 0;
    refresh(slot);
    int first = find_file(slot, name);
    if (first < 0) return 0;
    delete_file(slot, first);
    return 1;
}

int memcard_rename(const char *from, const char *to) {
    const char *n1, *n2;
    int s1 = parse_dev(from, &n1), s2 = parse_dev(to, &n2);
    swap_card();
    if (s1 < 0 || s1 != s2 || !present[s1] || read_only(s1)) return 0;
    refresh(s1);
    int first = find_file(s1, n1);
    if (first < 0 || find_file(s1, n2) >= 0) return 0;
    uint8_t *f = dir_frame(s1, first);
    memset(f + 0x0A, 0, 21);
    strncpy((char *)f + 0x0A, n2, 20);
    frame_checksum(f);
    card_changed(s1);
    return 1;
}

int memcard_format(const char *path) {
    const char *name;
    int slot = parse_dev(path, &name);
    swap_card();
    if (slot < 0 || !present[slot] || read_only(slot)) return 0;
    format_card(card[slot]);
    card_changed(slot);
    return 1;
}

/* ---- libcard low-level calls (port 0x00 = slot 1, 0x10 = slot 2) --------------------- */

static int port_slot(uint32_t port) { return (port >> 4) & 1; }

void memcard_info(uint32_t port) {
    swap_card();
    bios_post_event(SWCARD, present[port_slot(port)] ? EV_IOE : EV_TIMEOUT, 1);
}

int memcard_sector(uint32_t port, uint32_t sector, uint32_t buf, int write) {
    int slot = port_slot(port);
    swap_card();
    if (!present[slot]) { bios_post_event(SWCARD, EV_TIMEOUT, 1); return 1; }
    if (sector >= CARD_SIZE / FRAME) { bios_post_event(SWCARD, EV_ERROR, 1); return 0; }
    if (write && read_only(slot)) { bios_post_event(SWCARD, EV_ERROR, 1); return 0; }
    refresh(slot);
    uint8_t *f = card[slot] + sector * FRAME;
    for (int i = 0; i < FRAME; i++) {
        if (write) f[i] = (uint8_t)mem_r8(buf + i);
        else mem_w8(buf + i, f[i]);
    }
    if (write) card_changed(slot);
    bios_post_event(SWCARD, EV_IOE, 1);
    return 1;
}

/* The cards themselves stay as they are. No state is saved while a file is open. */
int memcard_open_files(void) { for (int i = 0; i < MAX_FD; i++) if (fds[i].used) return 1; return 0; }
void memcard_state(void) {
    ST(search_slot); ST(search_next); ST(search_pat);
    if (state_loading()) { memset(fds, 0, sizeof fds); unlisted = 1; }
}
