/* The game's program, translated to this processor's own code (ARM64) on the device.
 *
 * On Windows tools/recomp/recomp.py turns the MIPS code on the player's disc into C, and a
 * compiler makes a program of that. A phone or handheld has no compiler, so this file goes
 * straight from MIPS to ARM64: every function once, before the game starts, in well under a
 * few seconds. Nothing is looked up or decoded while playing: it is not an emulator's loop.
 *
 * What comes out does exactly what the C from recomp.py does, step by step (the same calls
 * into the runtime, the same counting of time), so games, save states and demos run alike.
 * Whoever changes one must change the other, and resume.c.
 *
 * Which functions there are comes from maps.c (addresses only); the code from the disc.
 *
 * Registers while translated code runs:
 *   x19 the Cpu    x20 psx_ram    x21 rc_tag_ram    x28 the table of helpers
 *   w22 a branch's condition or a jump's target, kept over the delay slot
 *   w23-w27 copies of MIPS registers (every write also goes to the Cpu at once, so they can be
 *           dropped at any time: at labels and after anything that may change registers)
 *   w8-w17 for the moment */
#include "translate.h"
#include "../runtime/hw.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int cdrom_find(const char *path, uint32_t *lba, uint32_t *size);
int cdrom_read_at(uint32_t lba, uint32_t offset, uint8_t *to, uint32_t bytes);

#if defined(__aarch64__)
#include <sys/mman.h>

/* ---- helpers the code calls -------------------------------------------------------------- */

static uint64_t h_r32(uint32_t a) { const uint32_t v = mem_r32(a); return v | (uint64_t)rc_tag(a) << 32; }
static uint32_t h_r16(uint32_t a) { return mem_r16(a); }
static uint32_t h_r16s(uint32_t a) { return (uint32_t)(int32_t)(int16_t)mem_r16(a); }
static uint32_t h_r8(uint32_t a) { return mem_r8(a); }
static uint32_t h_r8s(uint32_t a) { return (uint32_t)(int32_t)(int8_t)mem_r8(a); }
static void h_w32(uint32_t a, uint32_t v) { mem_w32(a, v); }
static void h_w32t(uint32_t a, uint32_t v, uint32_t tag) { mem_w32(a, v); rc_tag_set(a, tag); }
static void h_w16(uint32_t a, uint32_t v) { mem_w16(a, v); }
static void h_w8(uint32_t a, uint32_t v) { mem_w8(a, v); }
static void h_lwl(Cpu *c, uint32_t a, uint32_t rt) { c->r[rt] = mem_lwl(a, c->r[rt]); if ((a & 3) == 3) c->t[rt] = rc_tag(a); }
static void h_lwr(Cpu *c, uint32_t a, uint32_t rt) { c->r[rt] = mem_lwr(a, c->r[rt]); if ((a & 3) == 0) c->t[rt] = rc_tag(a); }
static void h_swl(Cpu *c, uint32_t a, uint32_t rt) { mem_swl(a, c->r[rt]); if ((a & 3) == 3) rc_tag_set(a, c->t[rt]); }
static void h_swr(Cpu *c, uint32_t a, uint32_t rt) { mem_swr(a, c->r[rt]); if ((a & 3) == 0) rc_tag_set(a, c->t[rt]); }
static void h_div(Cpu *c, uint32_t a, uint32_t b) { cpu_div(c, a, b); }
static void h_divu(Cpu *c, uint32_t a, uint32_t b) { cpu_divu(c, a, b); }
static void h_mfc2(Cpu *c, uint32_t reg, uint32_t rt) { c->r[rt] = gte_mfc2(c, (int)reg); if (reg >= 12 && reg <= 15) c->t[rt] = gte_tag(c, (int)reg); }
static void h_mtc2(Cpu *c, uint32_t reg, uint32_t rt) {
    if (reg >= 12 && reg <= 15) gte_mtc2t(c, (int)reg, c->r[rt], c->t[rt]); else gte_mtc2(c, (int)reg, c->r[rt]);
}
static void h_swc2(Cpu *c, uint32_t a, uint32_t reg) { mem_w32(a, gte_mfc2(c, (int)reg)); if (reg >= 12 && reg <= 15) rc_tag_set(a, gte_tag(c, (int)reg)); }

enum { H_R32, H_R16, H_R16S, H_R8, H_R8S, H_W32, H_W32T, H_W16, H_W8, H_LWL, H_LWR, H_SWL, H_SWR, H_DIV, H_DIVU,
       H_MFC2, H_CFC2, H_MTC2, H_CTC2, H_LWC2, H_SWC2, H_GTE, H_MTC0, H_RFE, H_EVENT, H_CALL, H_JUMP, H_SYSCALL,
       H_BREAK, H_INVALID, H_HOOK, H_HOOK_EXIT, H_COUNT };
#define F(f) (void *)(uintptr_t)(f)
static void *const helpers[H_COUNT] = {
    F(h_r32), F(h_r16), F(h_r16s), F(h_r8), F(h_r8s), F(h_w32), F(h_w32t), F(h_w16), F(h_w8), F(h_lwl), F(h_lwr), F(h_swl), F(h_swr),
    F(h_div), F(h_divu), F(h_mfc2), F(gte_cfc2), F(h_mtc2), F(gte_ctc2), F(gte_lwc2), F(h_swc2), F(gte_cmd), F(cop0_mtc0), F(cop0_rfe),
    F(recomp_event), F(recomp_call), F(recomp_jump), F(recomp_syscall), F(recomp_break), F(recomp_invalid), F(rc_hook), F(rc_hook_exit),
};

/* ---- writing ARM64 ------------------------------------------------------------------------- */

static uint32_t *out, *out_start, *out_end;
static int full;
static void e(uint32_t w) { if (out < out_end) *out++ = w; else full = 1; }

#define ZR 31u
#define CPU 19u
#define RAM 20u
#define TAGS 21u
#define KEPT 22u
#define TABLE 28u
#define OFF_R(n) ((uint32_t)offsetof(Cpu, r) + 4 * (n))
#define OFF_T(n) ((uint32_t)offsetof(Cpu, t) + 4 * (n))

static void ldr_w(uint32_t d, uint32_t base, uint32_t off) { e(0xB9400000u | off / 4 << 10 | base << 5 | d); }
static void str_w(uint32_t s, uint32_t base, uint32_t off) { e(0xB9000000u | off / 4 << 10 | base << 5 | s); }
static void ldr_x(uint32_t d, uint32_t base, uint32_t off) { e(0xF9400000u | off / 8 << 10 | base << 5 | d); }
static void str_x(uint32_t s, uint32_t base, uint32_t off) { e(0xF9000000u | off / 8 << 10 | base << 5 | s); }
static void mov_w(uint32_t d, uint32_t s) { if (d != s) e(0x2A0003E0u | s << 16 | d); }              /* orr d, wzr, s */
static void mov_x(uint32_t d, uint32_t s) { e(0xAA0003E0u | s << 16 | d); }
/* d = n op m; op: the instruction without registers */
static void op3(uint32_t op, uint32_t d, uint32_t n, uint32_t m) { e(op | m << 16 | n << 5 | d); }
#define ADD 0x0B000000u
#define SUB 0x4B000000u
#define AND 0x0A000000u
#define ORR 0x2A000000u
#define EOR 0x4A000000u
#define ORN 0x2A200000u
#define SUBS 0x6B000000u
#define LSLV 0x1AC02000u
#define LSRV 0x1AC02400u
#define ASRV 0x1AC02800u
static void imm_w(uint32_t d, uint32_t v) {
    if (v >> 16 == 0) e(0x52800000u | v << 5 | d);                                        /* movz */
    else if ((v & 0xFFFF) == 0) e(0x52A00000u | v >> 16 << 5 | d);                        /* movz, lsl 16 */
    else if (v >> 16 == 0xFFFF) e(0x12800000u | (~v & 0xFFFF) << 5 | d);                  /* movn */
    else { e(0x52800000u | (v & 0xFFFF) << 5 | d); e(0x72A00000u | v >> 16 << 5 | d); }   /* movz, movk */
}
/* d = n + v, n a real register (not zero: 31 means the stack here) */
static void add_imm(uint32_t d, uint32_t n, uint32_t v) {
    const uint32_t neg = 0u - v;
    if (n == ZR) imm_w(d, v);
    else if (v == 0) mov_w(d, n);
    else if (v < 4096) e(0x11000000u | v << 10 | n << 5 | d);
    else if (neg < 4096) e(0x51000000u | neg << 10 | n << 5 | d);
    else { imm_w(17, v); op3(ADD, d, n, 17); }
}
static void cmp_imm(uint32_t n, uint32_t v) {
    const uint32_t neg = 0u - v;
    if (n != ZR && v < 4096) e(0x7100001Fu | v << 10 | n << 5);                            /* subs wzr, n, #v */
    else if (n != ZR && neg < 4096 && neg) e(0x3100001Fu | neg << 10 | n << 5);           /* adds wzr, n, #-v */
    else { imm_w(17, v); op3(SUBS, ZR, n, 17); }
}
enum { EQ, NE, HS, LO, MI, PL, VS, VC, HI, LS, GE, LT, GT, LE };
static void cset(uint32_t d, uint32_t cond) { e(0x1A9F07E0u | (cond ^ 1) << 12 | d); }
static void call_helper(int h) { ldr_x(16, TABLE, (uint32_t)h * 8); e(0xD63F0000u | 16 << 5); }   /* blr */

/* ---- places still to be filled in ---- */

enum { FIX_B, FIX_BCOND };        /* 26 bits; 19 bits */
typedef struct { uint32_t *at; uint32_t pc; int kind; } Fix;
static Fix *fixes;                /* branches inside the function */
static unsigned n_fixes, cap_fixes;
typedef struct { uint32_t *at; uint32_t **to; } Link;
static Link *links;               /* calls to other functions */
static unsigned n_links, cap_links;

static void *grown(void *p, unsigned *cap, unsigned n, size_t each) {
    if (n < *cap) return p;
    *cap = *cap ? *cap * 2 : 1024;
    p = realloc(p, *cap * each);
    if (!p) { fprintf(stderr, "[translate] out of memory\n"); abort(); }
    return p;
}
static void patch(uint32_t *at, const uint32_t *to, int kind) {
    const int64_t d = to - at;
    if (at >= out_end) return;
    if (kind == FIX_B) *at |= (uint32_t)d & 0x03FFFFFFu;
    else { if (d < -(1 << 18) || d >= 1 << 18) full = 1; *at |= ((uint32_t)d & 0x7FFFFu) << 5; }
}
static void branch_to(uint32_t pc) {      /* b to a label of the function */
    fixes = grown(fixes, &cap_fixes, n_fixes, sizeof *fixes);
    fixes[n_fixes++] = (Fix){out, pc, FIX_B};
    e(0x14000000u);
}
static void link_to(uint32_t **entry, uint32_t op) {   /* b or bl to another function */
    links = grown(links, &cap_links, n_links, sizeof *links);
    links[n_links++] = (Link){out, entry};
    e(op);
}

/* ---- copies of MIPS registers ---- */

#define POOL 5
static struct { int mips; unsigned used; } pool[POOL];
static unsigned tick;
static void forget(void) { for (int i = 0; i < POOL; i++) pool[i].mips = 0; }
static void forget_one(uint32_t n) { for (int i = 0; i < POOL; i++) if (pool[i].mips == (int)n) pool[i].mips = 0; }
static uint32_t slot_for(uint32_t n, int load) {
    int best = 0;
    for (int i = 0; i < POOL; i++) if (pool[i].mips == (int)n) { pool[i].used = ++tick; return 23u + (uint32_t)i; }
    for (int i = 1; i < POOL; i++)       /* a free one, else the one not used for longest (never one of this instruction's) */
        if (pool[best].mips && (!pool[i].mips || pool[i].used < pool[best].used)) best = i;
    pool[best].mips = (int)n;
    pool[best].used = ++tick;
    if (load) ldr_w(23u + (uint32_t)best, CPU, OFF_R(n));
    return 23u + (uint32_t)best;
}
static uint32_t use(uint32_t n) { return n ? slot_for(n, 1) : ZR; }
static uint32_t def(uint32_t n) { return slot_for(n, 0); }
static void store(uint32_t n, uint32_t d) { str_w(d, CPU, OFF_R(n)); }

/* ---- memory: RAM directly, the rest through a helper, out of the way ---- */

typedef struct { uint32_t *from, *back; int helper; uint32_t reg, tag_of; } Slow;
static Slow *slows;
static unsigned n_slows, cap_slows;

/* w8: the address; leaves the place in RAM in w9. The branch for everything else goes to `from`. */
static uint32_t *ram_place(void) {
    e(0x12007109u);                      /* and w9, w8, #0x1FFFFFFF */
    e(0x7158013Fu);                      /* cmp w9, #0x600000 */
    uint32_t *from = out;
    e(0x54000000u | HS);
    e(0x12005129u);                      /* and w9, w9, #0x1FFFFF */
    return from;
}
static void slow(uint32_t *from, int helper, uint32_t reg, uint32_t tag_of) {
    slows = grown(slows, &cap_slows, n_slows, sizeof *slows);
    slows[n_slows++] = (Slow){from, out, helper, reg, tag_of};
}
static void address(uint32_t rs, uint32_t simm) { add_imm(8, use(rs), simm); }

static void load(uint32_t op, uint32_t rs, uint32_t rt, uint32_t simm) {
    static const struct { uint32_t ins; int helper; } how[] = {   /* ldr.. [x20, w9, uxtw] */
        [32 - 32] = {0x38E04800u, H_R8S}, [33 - 32] = {0x78E04800u, H_R16S}, [35 - 32] = {0xB8604800u, H_R32},
        [36 - 32] = {0x38604800u, H_R8}, [37 - 32] = {0x78604800u, H_R16},
    };
    address(rs, simm);
    const uint32_t d = rt ? def(rt) : 12;
    uint32_t *from = ram_place();
    e(how[op - 32].ins | 9 << 16 | RAM << 5 | d);
    if (op == 35 && rt) {
        e(0x53027D2Au);                  /* lsr w10, w9, #2 */
        e(0xB8605800u | 10 << 16 | TAGS << 5 | 11);      /* ldr w11, [x21, w10, uxtw #2] */
        str_w(11, CPU, OFF_T(rt));
    }
    slow(from, how[op - 32].helper, d, op == 35 ? rt : 0);
    if (rt) store(rt, d);
}
static void save(uint32_t op, uint32_t rs, uint32_t rt, uint32_t simm) {
    address(rs, simm);
    const uint32_t s = use(rt);
    uint32_t *from = ram_place();
    e((op == 40 ? 0x38204800u : op == 41 ? 0x78204800u : 0xB8204800u) | 9 << 16 | RAM << 5 | s);
    if (op == 43 && rt) {
        ldr_w(11, CPU, OFF_T(rt));
        e(0x53027D2Au);
        e(0xB8205800u | 10 << 16 | TAGS << 5 | 11);
    }
    slow(from, op == 40 ? H_W8 : op == 41 ? H_W16 : rt ? H_W32T : H_W32, s, rt);
}
static void slow_parts(void) {
    for (unsigned i = 0; i < n_slows; i++) {
        const Slow *s = &slows[i];
        patch(s->from, out, FIX_BCOND);
        mov_w(0, 8);
        if (s->helper >= H_W32) mov_w(1, s->reg);
        if (s->helper == H_W32T) ldr_w(2, CPU, OFF_T(s->tag_of));
        call_helper(s->helper);
        if (s->helper < H_W32) mov_w(s->reg, 0);
        if (s->helper == H_R32 && s->tag_of) { e(0xD360FC00u); str_w(0, CPU, OFF_T(s->tag_of)); }   /* lsr x0, x0, #32 */
        uint32_t *at = out;
        e(0x14000000u);
        patch(at, s->back, FIX_B);
    }
    n_slows = 0;
}

/* ---- one instruction, no branch (recomp.py: simple) ---- */

static void invalid(uint32_t pc, uint32_t w) { mov_x(0, CPU); imm_w(1, pc); imm_w(2, w); call_helper(H_INVALID); forget(); }

static void simple(uint32_t pc, uint32_t w) {
    const uint32_t op = w >> 26, rs = w >> 21 & 31, rt = w >> 16 & 31, rd = w >> 11 & 31, sa = w >> 6 & 31, fn = w & 63;
    const uint32_t imm = w & 0xFFFF, simm = (uint32_t)(int32_t)(int16_t)imm;
    uint32_t a, b, d;
    if (!w) return;
    switch (op) {
    case 0:
        switch (fn) {
        case 0: case 2: case 3:
            if (!rd) return;
            a = use(rt); d = def(rd);
            if (!sa) mov_w(d, a);
            else if (fn == 0) e(0x53000000u | (32 - sa) << 16 | (31 - sa) << 10 | a << 5 | d);      /* lsl */
            else e((fn == 2 ? 0x53007C00u : 0x13007C00u) | sa << 16 | a << 5 | d);                  /* lsr, asr */
            store(rd, d);
            return;
        case 4: case 6: case 7:
            if (!rd) return;
            a = use(rt); b = use(rs); d = def(rd);
            op3(fn == 4 ? LSLV : fn == 6 ? LSRV : ASRV, d, a, b);
            store(rd, d);
            return;
        case 12: mov_x(0, CPU); imm_w(1, pc); call_helper(H_SYSCALL); forget(); return;
        case 13: mov_x(0, CPU); imm_w(1, pc); imm_w(2, w >> 6 & 0xFFFFF); call_helper(H_BREAK); forget(); return;
        case 16: case 18:
            if (!rd) return;
            d = def(rd);
            ldr_w(d, CPU, fn == 16 ? (uint32_t)offsetof(Cpu, hi) : (uint32_t)offsetof(Cpu, lo));
            store(rd, d);
            return;
        case 17: case 19:
            str_w(use(rs), CPU, fn == 17 ? (uint32_t)offsetof(Cpu, hi) : (uint32_t)offsetof(Cpu, lo));
            return;
        case 24: case 25:
            a = use(rs); b = use(rt);
            e((fn == 24 ? 0x9B207C00u : 0x9BA07C00u) | b << 16 | a << 5 | 9);      /* smull, umull x9 */
            str_w(9, CPU, (uint32_t)offsetof(Cpu, lo));
            e(0xD360FC00u | 9 << 5 | 9);                                             /* lsr x9, x9, #32 */
            str_w(9, CPU, (uint32_t)offsetof(Cpu, hi));
            return;
        case 26: case 27:
            a = use(rs); b = use(rt);
            mov_x(0, CPU); mov_w(1, a); mov_w(2, b);
            call_helper(fn == 26 ? H_DIV : H_DIVU);
            return;
        case 32: case 33: case 37:
            if (!rd) return;
            if ((rs == 0) != (rt == 0)) {          /* a move: the tag goes along */
                const uint32_t f = rs ? rs : rt;
                ldr_w(11, CPU, OFF_T(f));
                a = use(f); d = def(rd);
                mov_w(d, a);
                store(rd, d);
                str_w(11, CPU, OFF_T(rd));
                return;
            }
            a = use(rs); b = use(rt); d = def(rd);
            op3(fn == 37 ? ORR : ADD, d, a, b);
            store(rd, d);
            return;
        case 34: case 35: case 36: case 38: case 39:
            if (!rd) return;
            a = use(rs); b = use(rt); d = def(rd);
            if (fn == 39) { op3(ORR, 9, a, b); op3(ORN, d, ZR, 9); }
            else op3(fn == 36 ? AND : fn == 38 ? EOR : SUB, d, a, b);
            store(rd, d);
            return;
        case 42: case 43:
            if (!rd) return;
            a = use(rs); b = use(rt); d = def(rd);
            op3(SUBS, ZR, a, b);
            cset(d, fn == 42 ? LT : LO);
            store(rd, d);
            return;
        }
        break;
    case 8: case 9:
        if (!rt) return;
        a = use(rs); d = def(rt);
        add_imm(d, a, simm);
        store(rt, d);
        return;
    case 10: case 11:
        if (!rt) return;
        a = use(rs); d = def(rt);
        if (simm == 0) op3(SUBS, ZR, a, ZR); else cmp_imm(a, simm);
        cset(d, op == 10 ? LT : LO);
        store(rt, d);
        return;
    case 12: case 13: case 14:
        if (!rt) return;
        a = use(rs); d = def(rt);
        imm_w(9, imm);
        op3(op == 12 ? AND : op == 13 ? ORR : EOR, d, a, 9);
        store(rt, d);
        return;
    case 15:
        if (!rt) return;
        d = def(rt);
        imm_w(d, imm << 16);
        store(rt, d);
        return;
    case 16:
        if (rs == 0) {
            if (!rt) return;
            d = def(rt);
            ldr_w(d, CPU, (uint32_t)offsetof(Cpu, cop0) + 4 * rd);
            store(rt, d);
            return;
        }
        if (rs == 4) { a = use(rt); mov_x(0, CPU); imm_w(1, rd); mov_w(2, a); call_helper(H_MTC0); return; }
        if (rs == 16 && fn == 16) { mov_x(0, CPU); call_helper(H_RFE); return; }
        break;
    case 18:
        if (w & 1u << 25) { mov_x(0, CPU); imm_w(1, w & 0x1FFFFFF); call_helper(H_GTE); return; }
        if (rs == 0) {
            if (!rt) return;
            mov_x(0, CPU); imm_w(1, rd); imm_w(2, rt); call_helper(H_MFC2);
            forget_one(rt);
            return;
        }
        if (rs == 2) {
            if (!rt) return;
            mov_x(0, CPU); imm_w(1, rd); call_helper(H_CFC2);
            d = def(rt); mov_w(d, 0); store(rt, d);
            return;
        }
        if (rs == 4) { mov_x(0, CPU); imm_w(1, rd); imm_w(2, rt); call_helper(H_MTC2); return; }
        if (rs == 6) { a = use(rt); mov_x(0, CPU); imm_w(1, rd); mov_w(2, a); call_helper(H_CTC2); return; }
        break;
    case 32: case 33: case 35: case 36: case 37: load(op, rs, rt, simm); return;
    case 34: case 38:
        if (!rt) return;
        address(rs, simm);
        mov_x(0, CPU); mov_w(1, 8); imm_w(2, rt);
        call_helper(op == 34 ? H_LWL : H_LWR);
        forget_one(rt);
        return;
    case 40: case 41: case 43: save(op, rs, rt, simm); return;
    case 42: case 46:
        address(rs, simm);
        mov_x(0, CPU); mov_w(1, 8); imm_w(2, rt);
        call_helper(op == 42 ? H_SWL : H_SWR);
        return;
    case 50: address(rs, simm); mov_x(0, CPU); imm_w(1, rt); mov_w(2, 8); call_helper(H_LWC2); return;
    case 58: address(rs, simm); mov_x(0, CPU); mov_w(1, 8); imm_w(2, rt); call_helper(H_SWC2); return;
    }
    invalid(pc, w);
}

/* ---- functions ---- */

typedef struct { uint32_t addr; uint32_t *code; } Entry;       /* where the translated code is entered */
typedef struct {
    uint32_t addr, n;
    const uint32_t *words;
    uint32_t *alts, *tables;
    unsigned n_alts, n_tables;
    int hook, hook_exit;
    uint32_t hook_arg, hook_ind;
} Func;
typedef struct {
    char name[9];
    int resident;
    unsigned n_funcs, n_entries, n_sig;
    Func *funcs;
    Entry *entries;                      /* sorted by address */
    RecompFuncEntry *table;
    RecompSig *sig;
} Module;

static Module *mods;
static unsigned n_mods;
static const Module *now;                /* the module being translated */

static Entry *entry_in(const Module *m, uint32_t addr) {
    unsigned lo = 0, hi = m->n_entries;
    while (lo < hi) {
        const unsigned mid = (lo + hi) / 2;
        if (m->entries[mid].addr < addr) lo = mid + 1; else hi = mid;
    }
    return lo < m->n_entries && m->entries[lo].addr == addr ? &m->entries[lo] : NULL;
}
/* A call that is known now: into the module itself or the one that is always there. */
static Entry *direct(uint32_t addr) {
    Entry *t = entry_in(now, addr);
    for (unsigned i = 0; i < n_mods && !t; i++) if (mods[i].resident && &mods[i] != now) t = entry_in(&mods[i], addr);
    return t;
}
static void call(uint32_t target) {
    Entry *t = direct(target);
    if (t) link_to(&t->code, 0x94000000u);
    else { mov_x(0, CPU); imm_w(1, target); call_helper(H_CALL); }
    forget();
}
static void enter(void) { e(0xA9BF7BFDu); }                       /* stp x29, x30, [sp, #-16]! */
static void leave(void) { e(0xA8C17BFDu); }                       /* ldp x29, x30, [sp], #16 */
static void ret(void) { leave(); e(0xD65F03C0u); }
static void jump_away(void) { leave(); mov_x(0, CPU); ldr_x(16, TABLE, H_JUMP * 8); e(0xD61F0000u | 16 << 5); }   /* w1: where */
static void tail(uint32_t target) {
    Entry *t = direct(target);
    if (t) { leave(); link_to(&t->code, 0x14000000u); }
    else { imm_w(1, target); jump_away(); }
}

enum { SIMPLE, BRANCH, JUMP, JAL, JR, JALR };
static int kind_of(uint32_t w) {
    const uint32_t op = w >> 26, fn = w & 63;
    if (op == 0) return fn == 8 ? JR : fn == 9 ? JALR : SIMPLE;
    return op == 1 || (op >= 4 && op <= 7) ? BRANCH : op == 2 ? JUMP : op == 3 ? JAL : SIMPLE;
}
static uint32_t branch_target(uint32_t pc, uint32_t w) { return pc + 4 + ((uint32_t)(int32_t)(int16_t)w << 2); }
static uint32_t jump_target(uint32_t pc, uint32_t w) { return ((pc + 4) & 0xF0000000u) | (w & 0x03FFFFFFu) << 2; }

static uint8_t *is_label;                /* by instruction, and one past the end and one more */
static uint32_t **place;                 /* where each label's code is */
static uint32_t cap_labels;

static void cycles(unsigned n) {
    if (!n) return;
    ldr_x(9, CPU, (uint32_t)offsetof(Cpu, cycles));
    for (; n > 4095; n -= 4095) e(0x91000000u | 4095 << 10 | 9 << 5 | 9);
    e(0x91000000u | n << 10 | 9 << 5 | 9);
    str_x(9, CPU, (uint32_t)offsetof(Cpu, cycles));
}
static void check(void) {                /* RC_CHECK: is a hardware event due? */
    ldr_x(9, CPU, (uint32_t)offsetof(Cpu, cycles));
    ldr_x(10, CPU, (uint32_t)offsetof(Cpu, next_event));
    e(0xEB00001Fu | 10 << 16 | 9 << 5);  /* cmp x9, x10 */
    uint32_t *at = out;
    e(0x54000000u | LO);
    mov_x(0, CPU);
    call_helper(H_EVENT);
    patch(at, out, FIX_BCOND);
}

static void function(const Func *f) {
    const uint32_t end = f->addr + 4 * f->n;
#define INSIDE(a) ((a) >= f->addr && (a) < end && !((a) & 3))
#define AT(a) (((a) - f->addr) / 4)
    if (f->n + 2 > cap_labels) {
        cap_labels = f->n + 1024;
        is_label = realloc(is_label, cap_labels);
        place = realloc(place, cap_labels * sizeof *place);
        if (!is_label || !place) abort();
    }
    memset(is_label, 0, f->n + 2);
    n_fixes = 0;
    for (unsigned i = 0; i < f->n_tables; i++) is_label[AT(f->tables[i])] = 1;
    for (unsigned i = 0; i < f->n_alts; i++) is_label[AT(f->alts[i])] = 1;
    for (uint32_t i = 0; i < f->n; i++) {
        const uint32_t pc = f->addr + 4 * i, w = f->words[i];
        const int k = kind_of(w);
        const uint32_t t = k == BRANCH ? branch_target(pc, w) : jump_target(pc, w);
        if ((k == BRANCH || k == JUMP) && INSIDE(t)) is_label[AT(t)] = 1;
    }
    /* a label on a delay slot needs one after it */
    for (uint32_t i = 0; i < f->n; i++) if (kind_of(f->words[i]) != SIMPLE && is_label[i + 1]) is_label[i + 2 <= f->n + 1 ? i + 2 : i + 1] = 1;

    /* the ways in */
    Entry *first = entry_in(now, f->addr);
    first->code = out;
    enter();
    forget();
    if (f->hook >= 0) { mov_x(0, CPU); imm_w(1, (uint32_t)f->hook); imm_w(2, f->hook_arg); imm_w(3, f->hook_ind); call_helper(H_HOOK); }
    if (f->hook >= 0 && f->hook_exit) {      /* the function, then the hook for its end */
        uint32_t *at = out;
        e(0x94000000u);
        mov_x(0, CPU); imm_w(1, (uint32_t)f->hook); call_helper(H_HOOK_EXIT);
        ret();
        patch(at, out, FIX_B);
        enter();
    }
    uint32_t *over = f->n_alts ? out : NULL;
    if (over) e(0x14000000u);
    for (unsigned i = 0; i < f->n_alts; i++) {
        entry_in(now, f->alts[i])->code = out;
        enter();
        branch_to(f->alts[i]);
    }
    if (over) patch(over, out, FIX_B);

    unsigned pending = 0;
    uint32_t skip = UINT32_MAX;
    for (uint32_t i = 0; i < f->n; i++) {
        const uint32_t pc = f->addr + 4 * i, w = f->words[i];
        if (i == skip) continue;             /* a delay slot, done with its branch */
        if (is_label[i]) { cycles(pending); pending = 0; forget(); place[i] = out; }
        const int k = kind_of(w);
        pending++;
        if (k == SIMPLE) { simple(pc, w); continue; }
        const int has_slot = i + 1 < f->n;
        const uint32_t d = has_slot ? f->words[i + 1] : 0, back = pc + 8, rs = w >> 21 & 31, rt = w >> 16 & 31, rd = w >> 11 & 31;
        if (has_slot) pending++;
        cycles(pending); pending = 0;
#define SLOT() do { if (has_slot) { if (kind_of(d) != SIMPLE) invalid(pc + 4, d); else simple(pc + 4, d); } } while (0)
#define LINK(n) do { const uint32_t l = def(n); imm_w(l, back); store(n, l); } while (0)
        if (k == BRANCH) {
            const uint32_t op = w >> 26, t = branch_target(pc, w);
            const int links_too = op == 1 && (rt & 0x1E) == 0x10, always = op == 4 && rs == rt;
            if (!always) {
                const uint32_t a = use(rs), b = op == 4 || op == 5 ? use(rt) : ZR;
                op3(SUBS, ZR, a, b);
                cset(KEPT, op == 4 ? EQ : op == 5 ? NE : op == 6 ? LE : op == 7 ? GT : rt & 1 ? GE : LT);
            }
            if (links_too) LINK(31);
            SLOT();
            uint32_t *not = out;
            if (!always) e(0x34000000u | KEPT);          /* cbz w22, past it */
            /* what is known about registers holds only if nothing was called */
            if (links_too) call(t);
            else if (INSIDE(t)) { if (t <= pc) check(); branch_to(t); }
            else tail(t);
            if (!always) patch(not, out, FIX_BCOND);
        } else if (k == JUMP) {
            const uint32_t t = jump_target(pc, w);
            SLOT();
            if (INSIDE(t)) { if (t <= pc) check(); branch_to(t); } else tail(t);
        } else if (k == JAL) {
            LINK(31);
            SLOT();
            call(jump_target(pc, w));
        } else if (k == JR && rs == 31) {
            SLOT();
            ret();
        } else if (k == JR) {
            mov_w(KEPT, use(rs));
            SLOT();
            check();
            if (f->n_tables) {
                const uint32_t lo = f->tables[0], n = (f->tables[f->n_tables - 1] - lo) / 4 + 1;
                imm_w(9, lo);
                op3(SUB, 9, KEPT, 9);                     /* w9 = (t - lo) turned right by 2: too big if not a multiple of 4 */
                e(0x13800000u | 9 << 16 | 2 << 10 | 9 << 5 | 9);
                imm_w(10, n);
                op3(SUBS, ZR, 9, 10);
                uint32_t *none = out;
                e(0x54000000u | HS);
                uint32_t *base = out;
                e(0x1000000Au);                           /* adr x10, the table */
                e(0xB8A05800u | 9 << 16 | 10 << 5 | 11); /* ldrsw x11, [x10, w9, uxtw #2] */
                e(0x8B000000u | 11 << 16 | 10 << 5 | 10);
                e(0xD61F0000u | 10 << 5);                 /* br x10 */
                if (base < out_end) *base |= (uint32_t)(out - base) << 5;
                uint32_t *table = out;
                for (uint32_t j = 0, q = 0; j < n; j++) {
                    if (q < f->n_tables && f->tables[q] == lo + 4 * j) {
                        fixes = grown(fixes, &cap_fixes, n_fixes, sizeof *fixes);
                        fixes[n_fixes++] = (Fix){out, f->tables[q++], 2 + (int)(out - table)};
                    }
                    e(0);
                }
                for (uint32_t j = 0; j < n; j++)          /* not one of the places: as below */
                    if (table + j < out_end && !table[j]) table[j] = (uint32_t)((uint8_t *)out - (uint8_t *)table);
                patch(none, out, FIX_BCOND);
            }
            mov_w(1, KEPT);
            jump_away();
        } else {                                          /* jalr */
            mov_w(KEPT, use(rs));
            if (rd) LINK(rd);
            SLOT();
            mov_x(0, CPU); mov_w(1, KEPT);
            call_helper(H_CALL);
            forget();
        }
        skip = i + 1;
        if (is_label[i + 1] && has_slot) {       /* something branches straight to the delay slot */
            branch_to(pc + 8);
            forget();
            place[i + 1] = out;
            SLOT();
        }
    }
    cycles(pending);                             /* off the end: on in whatever follows */
    if (is_label[f->n]) { forget(); place[f->n] = out; }
    tail(end);
    slow_parts();
    for (unsigned i = 0; i < n_fixes; i++) {
        uint32_t *to = place[AT(fixes[i].pc)];
        if (fixes[i].kind < 2) patch(fixes[i].at, to, fixes[i].kind);
        else if (fixes[i].at < out_end) *fixes[i].at = (uint32_t)(int32_t)((uint8_t *)to - (uint8_t *)(fixes[i].at - (fixes[i].kind - 2)));
    }
}

/* From the runtime (C) into translated code: `entries` stubs load x16 and come here. */
static uint32_t *write_gate(void) {
    uint32_t *at = out;
    e(0xA9BA7BFDu);                              /* stp x29, x30, [sp, #-96]! */
    e(0xA90153F3u); e(0xA9025BF5u); e(0xA90363F7u); e(0xA9046BF9u); e(0xA90573FBu);     /* x19-x28 */
    mov_x(CPU, 0);
    const void *const values[3] = {psx_ram, rc_tag_ram, helpers};
    const uint32_t regs[3] = {RAM, TAGS, TABLE};
    for (int i = 0; i < 3; i++) {
        const uint64_t v = (uint64_t)(uintptr_t)values[i];
        e(0xD2800000u | (uint32_t)(v & 0xFFFF) << 5 | regs[i]);
        for (uint32_t s = 1; s < 4; s++) e(0xF2800000u | s << 21 | (uint32_t)(v >> 16 * s & 0xFFFF) << 5 | regs[i]);
    }
    e(0xD63F0000u | 16 << 5);                    /* blr x16 */
    e(0xA94153F3u); e(0xA9425BF5u); e(0xA94363F7u); e(0xA9446BF9u); e(0xA94573FBu);
    e(0xA8C67BFDu);
    e(0xD65F03C0u);
    return at;
}
static RecompFunc write_stub(uint32_t *code, uint32_t *gate) {
    uint32_t *at = out;
    const int64_t d = (uint8_t *)code - (uint8_t *)out, page = (int64_t)((uintptr_t)code >> 12) - (int64_t)((uintptr_t)out >> 12);
    (void)d;
    e(0x90000000u | ((uint32_t)page & 3) << 29 | ((uint32_t)(page >> 2) & 0x7FFFF) << 5 | 16);    /* adrp x16 */
    e(0x91000000u | ((uint32_t)(uintptr_t)code & 0xFFF) << 10 | 16 << 5 | 16);
    uint32_t *b = out;
    e(0x14000000u);
    patch(b, gate, FIX_B);
    RecompFunc f;
    memcpy(&f, &at, sizeof f);
    return f;
}

/* ---- the maps ---- */

static const unsigned char *rd;
static uint32_t leb(void) { uint32_t v = 0, s = 0; for (;;) { const unsigned char b = *rd++; v |= (uint32_t)(b & 127) << s; if (b < 128) return v; s += 7; } }
static uint32_t u32(void) { uint32_t v; memcpy(&v, rd, 4); rd += 4; return v; }

static uint32_t crc_of(const uint8_t *p, size_t n) {
    static uint32_t t[256];
    if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; t[i] = c; }
    uint32_t c = ~0u;
    while (n--) c = t[(c ^ *p++) & 255] ^ c >> 8;
    return ~c;
}
static int by_address(const void *a, const void *b) {
    const uint32_t x = ((const Entry *)a)->addr, y = ((const Entry *)b)->addr;
    return x < y ? -1 : x > y;
}

/* Memory that lives as long as the program: a game is translated once. */
static void *keep(size_t n) { void *p = calloc(n ? n : 1, 1); if (!p) abort(); return p; }

static int read_module(Module *m, const GameInfo *game, uint32_t archive, char *why, size_t size) {
    memcpy(m->name, rd, 8); rd += 8;
    const uint32_t entry = u32(), base = u32(), bytes = u32(), crc = u32();
    uint8_t *data = keep(bytes + 4);
    uint32_t lba, got;
    if (entry == UINT32_MAX) {                   /* the program itself */
        if (!cdrom_find(game->exe, &lba, &got) && !(game->exe2 && cdrom_find(game->exe2, &lba, &got))) got = 0;
        if (got != bytes || !cdrom_read_at(lba, 0, data, bytes)) got = 0;
    } else {
        uint16_t at[2];                          /* its first and last sector in the archive */
        got = cdrom_read_at(archive, 2 + 2 * entry, (uint8_t *)at, 4) && (uint32_t)(at[1] - at[0]) * 2048 == bytes
           && cdrom_read_at(archive, at[0] * 2048u, data, bytes) ? bytes : 0;
    }
    if (!got || crc_of(data, bytes) != crc) {
        snprintf(why, size, "This disc image of %s is not the release this app knows (%s, %s), or it is damaged (%s).",
                 game->title, game->region, game->volume, m->name);
        return 0;
    }
    m->resident = *rd++;
    m->n_funcs = leb();
    m->funcs = keep(m->n_funcs * sizeof *m->funcs);
    uint32_t at = base;
    unsigned total = 0;
    for (unsigned i = 0; i < m->n_funcs; i++) {
        Func *f = &m->funcs[i];
        f->addr = at += 4 * leb();
        f->n = leb();
        f->words = (const uint32_t *)(void *)(data + (f->addr - base));
        for (int k = 0; k < 2; k++) {
            const unsigned n = leb();
            uint32_t *list = keep(n * sizeof *list), last = f->addr;
            for (unsigned j = 0; j < n; j++) list[j] = last += 4 * leb();
            if (k) { f->tables = list; f->n_tables = n; } else { f->alts = list; f->n_alts = n; }
        }
        f->hook = -1;
        const int hook = *rd++;
        if (hook) { f->hook = *rd++; f->hook_arg = u32(); f->hook_ind = u32(); f->hook_exit = hook == 2; }
        total += 1 + f->n_alts;
    }
    m->n_entries = total;
    m->entries = keep(total * sizeof *m->entries);
    m->table = keep(total * sizeof *m->table);
    total = 0;
    for (unsigned i = 0; i < m->n_funcs; i++) {
        m->entries[total++].addr = m->funcs[i].addr;
        for (unsigned j = 0; j < m->funcs[i].n_alts; j++) m->entries[total++].addr = m->funcs[i].alts[j];
    }
    qsort(m->entries, total, sizeof *m->entries, by_address);
    m->n_sig = leb();
    m->sig = keep(m->n_sig * sizeof *m->sig);
    for (unsigned i = 0; i < m->n_sig; i++) { m->sig[i].addr = u32(); memcpy(&m->sig[i].word, data + (m->sig[i].addr - base), 4); }
    return 1;
}

#define ROOM (256u << 20)            /* address space; only what is used becomes memory */

int translate_game(const GameInfo *game, char *why, size_t size) {
    const TranslateMap *tm = NULL;
    for (unsigned i = 0; i < recomp_game_count; i++) if (translate_maps[i].game == game) tm = &translate_maps[i];
    if (!tm) { snprintf(why, size, "This app does not know that game."); return 0; }
    if (*tm->module_count) return 1;             /* already done */
    const uint64_t t0 = SDL_GetTicksNS();
    uint32_t archive = 0, bytes;
    if (!cdrom_find("GG/COM/FDAT.T", &archive, &bytes)) {
        snprintf(why, size, "The disc image of %s can't be read: a file is missing on it.", game->title);
        return 0;
    }
    rd = tm->map;
    n_mods = leb();
    mods = keep(n_mods * sizeof *mods);
    for (unsigned i = 0; i < n_mods; i++) if (!read_module(&mods[i], game, archive, why, size)) return 0;
    const uint64_t t1 = SDL_GetTicksNS();

    out = out_start = mmap(NULL, ROOM, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (out == MAP_FAILED) { snprintf(why, size, "Not enough memory to prepare the game."); return 0; }
    out_end = out + ROOM / 4;
    full = 0; n_links = 0;
    uint32_t *gate = write_gate();
    unsigned functions = 0, instructions = 0;
    for (unsigned i = 0; i < n_mods; i++) {
        now = &mods[i];
        for (unsigned j = 0; j < now->n_funcs; j++) { function(&now->funcs[j]); functions++; instructions += now->funcs[j].n; }
    }
    for (unsigned i = 0; i < n_links; i++) patch(links[i].at, *links[i].to, FIX_B);
    for (unsigned i = 0; i < n_mods; i++) {
        Module *m = &mods[i];
        for (unsigned j = 0; j < m->n_entries; j++) m->table[j] = (RecompFuncEntry){m->entries[j].addr, write_stub(m->entries[j].code, gate)};
        tm->modules[i] = (RecompModule){m->name, m->resident, m->table, &m->n_entries, m->sig, &m->n_sig};
    }
    const size_t used = (size_t)((uint8_t *)out - (uint8_t *)out_start);
    if (full) { snprintf(why, size, "Something went wrong while preparing the game (too large)."); return 0; }
    /* from here on it can be run, no longer changed */
    if (mprotect(out_start, ROOM, PROT_READ | PROT_EXEC)) { snprintf(why, size, "This device does not let the app prepare the game."); return 0; }
    __builtin___clear_cache((char *)out_start, (char *)out);
    munmap((uint8_t *)out_start + ((used + 0xFFFF) & ~(size_t)0xFFFF), ROOM - ((used + 0xFFFF) & ~(size_t)0xFFFF));
    free(fixes); free(links); free(slows); free(is_label); free(place);
    fixes = NULL; links = NULL; slows = NULL; is_label = NULL; place = NULL;
    cap_fixes = cap_links = cap_slows = cap_labels = 0;
    *tm->module_count = n_mods;
    fprintf(stderr, "[translate] %u functions, %u instructions: %.1f MB of code; disc %.2f s, translating %.2f s\n",
            functions, instructions, (double)used / 1e6, (double)(t1 - t0) / 1e9, (double)(SDL_GetTicksNS() - t1) / 1e9);
    return 1;
}

#else
int translate_game(const GameInfo *game, char *why, size_t size) {
    (void)game;
    snprintf(why, size, "This version has no translator for this processor.");
    return 0;
}
#endif
