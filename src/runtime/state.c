/* Save states: the whole console in a file, at any moment of the game.
 *
 * A state is saved when the game is about to call a function through recomp_call, outside
 * interrupts: only there is its place in the program known (one address, resume.c does the
 * rest). That happens many times a picture. The best moment is one near the game's main loop,
 * where little is left to finish: the stack pointer tells, so the first video frames after
 * the wish only watch how high it gets, and the state is saved when it is there again.
 *
 * Loading drops the program's own stack (longjmp in runtime_boot) and goes on from the state.
 * The memory cards are not part of a state: a card saved to since is never set back.
 *
 * File: header, picture, then every part's variables with a mark after each. Numbers are as
 * in memory: all systems this runs on are 64-bit and little-endian. */
#include "hw.h"
#include "state.h"
#include <SDL3/SDL.h>
#include <string.h>

#define MAGIC "ACSTATE"
#define VERSION 1                       /* goes up when any part's variables change */
typedef struct {
    char magic[8];
    uint32_t version, disc, pc, size;   /* size: of what follows the picture */
    char game[16];
    int64_t time;
    uint32_t reserved[4];
} Head;

/* ---- in and out ---- */
static enum { SAVE, COUNT, LOAD } way;
static uint8_t *buf;
static size_t at, cap;
static int bad;
static uint32_t now_pc;

int state_loading(void) { return way == LOAD; }

void state_io(void *p, size_t n) {
    if (way == SAVE) {
        if (at + n > cap) {
            size_t more = (at + n) * 3 / 2;
            uint8_t *b = SDL_realloc(buf, more);
            if (!b) { bad = 1; return; }
            buf = b; cap = more;
        }
        memcpy(buf + at, p, n);
    } else {
        if (bad || n > cap - at) { bad = 1; return; }
        if (way == LOAD) memcpy(p, buf + at, n);
    }
    at += n;
}

uint32_t state_u32(uint32_t v) {
    if (way == SAVE) { ST(v); return v; }
    if (bad || cap - at < 4) { bad = 1; return 0; }
    memcpy(&v, buf + at, 4);
    at += 4;
    return v;
}

static void parts(void) {
    static void (*const part[])(void) = {
        runtime_state, sched_state, bios_state, io_state, dma_state, gpu_state, gte_state,
        mdec_state, cdrom_state, spu_state, sio_state, memcard_state, aim_state,
    };
    for (uint32_t i = 0; i < sizeof part / sizeof part[0]; i++) {
        part[i]();
        if (state_u32(0xAC000000u + i) != 0xAC000000u + i) bad = 1;
    }
}

/* ---- files ---- */
static char folder[1000];
static int changes;
int state_changes(void) { return changes; }

void state_folder(const char *dir) { snprintf(folder, sizeof folder, "%s/States", dir); }

static const char *slot_path(int slot) {
    static char path[1100];
    if (slot) snprintf(path, sizeof path, "%s/state %d.sav", folder, slot);
    else snprintf(path, sizeof path, "%s/quick.sav", folder);
    return path;
}

static int head_ok(const Head *h) {
    return !memcmp(h->magic, MAGIC, sizeof h->magic) && h->version == VERSION && !strncmp(h->game, GI->id, sizeof h->game - 1);
}

int state_info(int slot, StateInfo *out) {
    out->used = 0;
    if (!folder[0]) return 0;
    SDL_IOStream *f = SDL_IOFromFile(slot_path(slot), "rb");
    if (!f) return 0;
    Head h;
    if (SDL_ReadIO(f, &h, sizeof h) == sizeof h && head_ok(&h) && SDL_ReadIO(f, out->rgba, sizeof out->rgba) == sizeof out->rgba) {
        out->used = 1;
        out->time = h.time;
    }
    SDL_CloseIO(f);
    return out->used;
}

void state_delete(int slot) { SDL_RemovePath(slot_path(slot)); changes++; }

static int save_file(const char *path) {
    static uint32_t pic[STATE_TW * STATE_TH];
    Head h;
    SDL_Time t = 0;
    memset(&h, 0, sizeof h);
    memcpy(h.magic, MAGIC, sizeof MAGIC);
    h.version = VERSION;
    h.disc = (uint32_t)cdrom_disc();
    h.pc = now_pc;
    SDL_strlcpy(h.game, GI->id, sizeof h.game);
    SDL_GetCurrentTime(&t);
    h.time = t / 1000000000;
    way = SAVE; at = 0; bad = 0;
    parts();
    if (bad) return 0;
    h.size = (uint32_t)at;
    memset(pic, 0, sizeof pic);
    host_picture(pic, STATE_TW, STATE_TH);
    /* to a new file first: a full disk must not cost the state there was */
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.new", path);
    SDL_IOStream *f = SDL_IOFromFile(tmp, "wb");
    if (!f) return 0;
    int ok = SDL_WriteIO(f, &h, sizeof h) == sizeof h && SDL_WriteIO(f, pic, sizeof pic) == sizeof pic && SDL_WriteIO(f, buf, at) == at;
    if (!SDL_CloseIO(f)) ok = 0;
    if (ok && !SDL_RenamePath(tmp, path)) { SDL_RemovePath(path); ok = SDL_RenamePath(tmp, path); }
    if (!ok) SDL_RemovePath(tmp);
    return ok;
}

/* NULL when it is in; else why not. Nothing has changed then. */
static const char *load_file(const char *path) {
    size_t n = 0;
    uint8_t *file = SDL_LoadFile(path, &n);
    if (!file) return "Nothing saved there";
    Head h;
    const size_t skip = sizeof h + sizeof(uint32_t) * STATE_TW * STATE_TH;
    const char *why = NULL;
    if (n < skip || (memcpy(&h, file, sizeof h), !head_ok(&h)) || h.size != n - skip) why = "This save state can't be used";
    else if (!cdrom_has((int)h.disc)) why = h.disc ? "This save state needs disc 2" : "This save state needs disc 1";
    if (!why) {
        uint8_t *own = buf;
        size_t own_cap = cap;
        buf = file + skip; cap = h.size;
        way = COUNT; at = 0; bad = 0;
        parts();
        if (bad || at != cap) why = "This save state can't be used";
        else if (!cdrom_put((int)h.disc)) why = "The disc could not be read";
        else {
            way = LOAD; at = 0;
            parts();
            now_pc = h.pc;
        }
        buf = own; cap = own_cap; way = SAVE;
    }
    SDL_free(file);
    return why;
}

/* ---- when ---- */
static int save_slot = -1, load_slot = -1;
static struct { int frame, load; const char *path; } tests[8];   /* --save-state, --load-state */
static int n_tests, frames;
static const char *save_path;
static int waited;                      /* video frames since the wish */
static uint32_t highest;

static void done(const char *text) {
    fprintf(stderr, "[state] %s\n", text);
    overlay_toast(text);
}

void state_save(int slot) {
    if (!folder[0] || load_slot >= 0) return;
    save_slot = slot; waited = 0; highest = 0;
    g_state_want = 1;
}
void state_load(int slot) { if (folder[0]) { load_slot = slot; g_state_want = 0; save_slot = -1; } }

int state_test(const char *spec, int load) {
    int used = 0;
    if (n_tests == 8 || sscanf(spec, "%d:%n", &tests[n_tests].frame, &used) != 1 || !used) return 0;
    tests[n_tests].load = load;
    tests[n_tests++].path = spec + used;
    return 1;
}

#define WATCH 10                        /* missions draw a picture every 2-4 video frames */
void state_point(Cpu *c, uint32_t pc) {
    if (sched_in_irq() || bios_nested() || memcard_open_files() || hooks_open()) return;
    uint32_t sp = c->r[29] & 0x1FFFFFFFu;
    if (waited < WATCH) { if (sp > highest) highest = sp; return; }
    if (sp < highest && waited < WATCH + 30) return;
    g_state_want = 0;
    now_pc = pc;
    const char *path = save_slot >= 0 ? slot_path(save_slot) : save_path;
    if (save_slot >= 0) SDL_CreateDirectory(folder);
    int ok = save_file(path);
    fprintf(stderr, "[state] frame %d, going to %08X from %08X, stack %08X\n", frames, pc, c->r[31], c->r[29]);
    done(!ok ? "The state could not be saved" : save_slot == 0 ? "Quick save done" : "State saved");
    changes++;
    save_slot = -1;
}

void state_vblank(void) {
    frames++;
    const char *load = NULL;
    for (int i = 0; i < n_tests; i++) {
        if (tests[i].frame != frames) continue;
        if (tests[i].load) load = tests[i].path;
        else { save_path = tests[i].path; save_slot = -1; waited = 0; highest = 0; g_state_want = 1; }
    }
    if (g_state_want && ++waited > 180) {
        g_state_want = 0;
        save_slot = -1;
        done("Can't save a state just now. Try again in a moment");
    }
    if (load_slot < 0 && !load) return;
    const char *why = load_file(load ? load : slot_path(load_slot));
    int quick = load_slot == 0;
    load_slot = -1;
    if (why) { done(why); return; }
    g_state_want = 0;
    done(quick ? "Quick save loaded" : "State loaded");
    runtime_go(now_pc);                 /* does not return */
}
