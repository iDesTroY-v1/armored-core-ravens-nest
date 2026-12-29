/* What the second screen of a two-screen device shows (the AYN Thor): armour, energy, weapons,
 * radar and a map of the level, read from the game's own memory. Android's side draws it
 * (android/java/trilogy/ac/Panel.java); here it is only collected, a few times a second.
 *
 * The pilot's block is the one the cockpit display goes by. All games have it in the same order,
 * a little shifted; places are given from the weapon in use (game.txt weapon_fixed). Machines:
 * see aim.c. */
#include "hw.h"
#include "platform.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *id;
    uint32_t e_max, e_red, radar, count, weapons, stride;   /* from the weapon in use */
} Places;
static const Places PLACES[] = {
    {"ac1-us", 0x24C, 0x252, 0x258, 0x2C0, 0x2C2, 0x3C},
    {"acpp-us", 0x252, 0x258, 0x25E, 0x2C6, 0x2C8, 0x3E},
    {"moa-us", 0x252, 0x258, 0x25E, 0x2C7, 0x2C8, 0x3E},
};

/* The time left, in pictures (22 a second), as the cockpit display reads it: each engine has its own
 * place, and is known by where the player's machine is. 0: no limit. */
static const uint32_t CLOCKS[][2] = {
    {0x801A26B8u, 0x8019F52Cu}, {0x8019B550u, 0x8019B494u},                              /* Armored Core */
    {0x801E2DE0u, 0x80097A2Cu}, {0x801C8E28u, 0x800904A4u}, {0x801D1D20u, 0x800956E4u}, {0x801C81A0u, 0x8008F81Cu},   /* Project Phantasma */
    {0x801E7248u, 0x800A0DC4u}, {0x801CF9A8u, 0x80098E34u}, {0x801D8C08u, 0x8009EFDCu}, {0x801CEC80u, 0x8009810Cu},   /* Master of Arena */
};
static int time_left(uint32_t me) {
    for (size_t i = 0; i < sizeof CLOCKS / sizeof *CLOCKS; i++)
        if (CLOCKS[i][0] == me) return (int)mem_r16(CLOCKS[i][1]) * 100 / 22;             /* 1/100 s */
    return 0;
}

int g_panel = 1;                 /* setting: use the second screen */
static uint32_t pieces;          /* the level's pieces (aim.c, hook "pieces") */
void panel_pieces(uint32_t table) { pieces = table; }

static int s16(uint32_t a) { return (int16_t)mem_r16(a); }

/* The level from above: x0, z0, x1, z1, lowest and highest y of each piece. */
static short map[512 * 6];
static int map_n;
static int map_changed(void) {
    static short now[512 * 6];
    int n = 0;
    for (uint32_t i = 0; pieces && i < 512; i++) {
        uint32_t a = pieces + i * 64;
        if (!mem_r32(a + 0x28) || s16(a + 0x1E) < 0) continue;
        int x0 = s16(a + 0x18), x1 = s16(a + 0x20), z0 = s16(a + 0x1C), z1 = s16(a + 0x24);
        if (x1 <= x0 || z1 <= z0) continue;
        short *o = now + 6 * n++;
        o[0] = (short)x0; o[1] = (short)z0; o[2] = (short)x1; o[3] = (short)z1;
        o[4] = (short)s16(a + 0x22); o[5] = (short)s16(a + 0x1A);    /* y grows downwards */
    }
    if (n == map_n && !memcmp(now, map, sizeof(short) * 6 * (size_t)n)) return 0;
    memcpy(map, now, sizeof(short) * 6 * (size_t)n);
    map_n = n;
    return 1;
}

/* How long the list of machines is depends on the engine (an arena fight's has two), and other
 * data follows it: a machine points to its model and to the routine that moves it. */
static int is_machine(uint32_t a, uint32_t move) {
    const uint32_t model = mem_r32(a), routine = mem_r32(a + move);
    return model >= 0x80010000u && model < 0x80200000u && !(model & 3) &&
           routine >= GI->engine_lo && routine < 0x80200000u && !(routine & 3);
}

/* Everything else, as one row of numbers; Panel.java names them. */
int panel_collect(int *v, char names[PANEL_WEAPONS][24]) {
    memset(v, 0, sizeof(int) * PANEL_N);
    memset(names, 0, PANEL_WEAPONS * 24);
    const Places *p = NULL;
    for (size_t i = 0; i < sizeof PLACES / sizeof *PLACES; i++) if (!strcmp(PLACES[i].id, GI->id)) p = &PLACES[i];
    uint32_t me = aim_player();
    if (!aim_in_mission() || !me) return 0;
    const uint32_t armour = GI->machine_layout ? 0x168 : 0x160, stride = GI->machine_layout ? 0x178 : 0x170;
    v[0] = 1;
    v[1] = ((int)mem_r16(me + armour) + 3) / 4; v[2] = (int)mem_r16(me + armour + 2) / 4;
    v[6] = v[1] * 10 <= v[2] ? 2 : 0;
    v[8] = s16(me + 8); v[9] = s16(me + 10); v[10] = s16(me + 12); v[11] = s16(me + 0x12);
    if (p) {
        uint32_t w = GI->weapon_fixed;
        v[3] = (int)mem_r16(w + 6); v[4] = (int)mem_r16(w + p->e_max); v[5] = (int)mem_r16(w + p->e_red);
        v[6] |= mem_r16(w + 8) & 1;                                  /* used up: charging */
        v[7] = time_left(me);
        v[12] = (int)mem_r16(w + p->radar);
        v[13] = mem_r8(w + 1);
        int n = mem_r8(w + p->count);
        v[14] = n = n > PANEL_WEAPONS ? 0 : n;
        for (int i = 0; i < n; i++) {
            uint32_t a = w + p->weapons + (uint32_t)i * p->stride;
            v[16 + 2 * i] = (int)mem_r16(a + 0x10); v[17 + 2 * i] = (int)mem_r16(a + 0xE);
            char *o = names[i];
            for (int k = 0; k < 18; k++) {
                int ch = mem_r8(a + 0x2A + (uint32_t)k);
                if (!ch) break;
                if (ch == ' ' && o == names[i]) continue;       /* they are set to the right */
                *o++ = ch >= 32 && ch < 127 ? (char)ch : ' ';
            }
        }
    }
    /* the machines the game's own radar shows, within its reach */
    int n = 0, *b = v + 16 + 2 * PANEL_WEAPONS;
    for (uint32_t i = 1; i < 16; i++) {
        uint32_t a = me + i * stride;
        if (!mem_r32(a)) continue;                                   /* a free place */
        if (!is_machine(a, GI->machine_layout ? 0x54 : 0x4C)) break;  /* past the end */
        if ((mem_r16(a + 0x38) & 0x12) || (GI->machine_layout && mem_r8(a + 0x16E))) continue;
        int dx = s16(a + 8) - v[8], dz = s16(a + 12) - v[10], reach = v[12];
        if ((int64_t)dx * dx + (int64_t)dz * dz > (int64_t)reach * reach) continue;
        b[0] = s16(a + 8); b[1] = s16(a + 10); b[2] = s16(a + 12); b[3] = (mem_r16(a + 0x36) & 7) == 1;
        b += 4; n++;
    }
    v[15] = n;
    return 1;
}

/* Once per video frame. */
void panel_vblank(void) {
    static int count, shown = -1, was_on = -1;
    if (was_on != g_panel) { was_on = g_panel; platform_panel_on(g_panel); shown = -1; }
    if (!g_panel) return;
    if (++count % 2) return;
    int v[PANEL_N];
    char names[PANEL_WEAPONS][24];
    int now = panel_collect(v, names);
    /* paused, or the area map open: machines stand still, but it is still the mission */
    static const void *engine;
    if (now) engine = overlay_engine();
    else if (shown == 1 && engine == overlay_engine()) return;
    if (!now && shown == 0) return;                /* outside missions nothing moves */
    if (now && (shown != 1 || count % 60 == 0) && map_changed()) platform_panel_map(map, map_n);
    shown = now;
    platform_panel(v, PANEL_N, names);
}
