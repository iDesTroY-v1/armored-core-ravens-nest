/* Carrying on from the middle of the game's program (after loading a save state).
 *
 * The recompiled functions are C functions: while one runs, its place and its callers' are on
 * this program's own stack, which no file can hold. The PS1's stack in RAM says the same,
 * though: every return address is there or in $ra. So the functions that were running when
 * the state was saved are finished here, instruction by instruction from the game's code in
 * RAM. Whatever they call runs as recompiled code again, as does everything once they have
 * returned; what stays here is little more than the game's main loop.
 *
 * What an instruction does must match tools/recomp/recomp.py. */
#include "hw.h"
#include "state.h"

RecompFunc runtime_lookup(uint32_t addr);

#define OP(w) ((w) >> 26)
#define RS(w) (((w) >> 21) & 31)
#define RT(w) (((w) >> 16) & 31)
#define RD(w) (((w) >> 11) & 31)
#define SA(w) (((w) >> 6) & 31)
#define FN(w) ((w) & 63)

static void set(Cpu *c, uint32_t n, uint32_t v) { if (n) c->r[n] = v; }

/* anything but a jump or branch */
static void simple(Cpu *c, uint32_t pc, uint32_t w) {
    uint32_t s = c->r[RS(w)], t = c->r[RT(w)], imm = w & 0xFFFF, simm = (uint32_t)(int32_t)(int16_t)imm, a = s + simm;
    uint32_t rt = RT(w), rd = RD(w), rs = RS(w);
    if (!w) return;
    switch (OP(w)) {
    case 0:
        switch (FN(w)) {
        case 0: set(c, rd, t << SA(w)); return;
        case 2: set(c, rd, t >> SA(w)); return;
        case 3: set(c, rd, (uint32_t)((int32_t)t >> SA(w))); return;
        case 4: set(c, rd, t << (s & 31)); return;
        case 6: set(c, rd, t >> (s & 31)); return;
        case 7: set(c, rd, (uint32_t)((int32_t)t >> (s & 31))); return;
        case 12: recomp_syscall(c, pc); return;
        case 13: recomp_break(c, pc, (w >> 6) & 0xFFFFF); return;
        case 16: set(c, rd, c->hi); return;
        case 17: c->hi = s; return;
        case 18: set(c, rd, c->lo); return;
        case 19: c->lo = s; return;
        case 24: { int64_t p = (int64_t)(int32_t)s * (int32_t)t; c->lo = (uint32_t)p; c->hi = (uint32_t)((uint64_t)p >> 32); return; }
        case 25: { uint64_t p = (uint64_t)s * t; c->lo = (uint32_t)p; c->hi = (uint32_t)(p >> 32); return; }
        case 26: cpu_div(c, s, t); return;
        case 27: cpu_divu(c, s, t); return;
        case 32: case 33: case 37:
            if (rd && (rs == 0) != (rt == 0)) { uint32_t f = rs ? rs : rt; c->r[rd] = c->r[f]; c->t[rd] = c->t[f]; return; }
            set(c, rd, FN(w) == 37 ? s | t : s + t); return;
        case 34: case 35: set(c, rd, s - t); return;
        case 36: set(c, rd, s & t); return;
        case 38: set(c, rd, s ^ t); return;
        case 39: set(c, rd, ~(s | t)); return;
        case 42: set(c, rd, (int32_t)s < (int32_t)t); return;
        case 43: set(c, rd, s < t); return;
        }
        break;
    case 8: case 9: set(c, rt, a); return;
    case 10: set(c, rt, (int32_t)s < (int32_t)simm); return;
    case 11: set(c, rt, s < simm); return;
    case 12: set(c, rt, s & imm); return;
    case 13: set(c, rt, s | imm); return;
    case 14: set(c, rt, s ^ imm); return;
    case 15: set(c, rt, imm << 16); return;
    case 16:
        if (rs == 0) { set(c, rt, c->cop0[rd]); return; }
        if (rs == 4) { cop0_mtc0(c, (int)rd, t); return; }
        if (rs == 16 && FN(w) == 16) { cop0_rfe(c); return; }
        break;
    case 18:
        if (w & (1u << 25)) { gte_cmd(c, w & 0x1FFFFFF); return; }
        if (rs == 0) {
            if (!rt) return;
            c->r[rt] = gte_mfc2(c, (int)rd);
            if (rd >= 12 && rd <= 15) c->t[rt] = gte_tag(c, (int)rd);
            return;
        }
        if (rs == 2) { if (rt) c->r[rt] = gte_cfc2(c, (int)rd); return; }
        if (rs == 4) { if (rd >= 12 && rd <= 15) gte_mtc2t(c, (int)rd, t, c->t[rt]); else gte_mtc2(c, (int)rd, t); return; }
        if (rs == 6) { gte_ctc2(c, (int)rd, t); return; }
        break;
    case 32: { uint32_t v = mem_r8(a); set(c, rt, (uint32_t)(int32_t)(int8_t)v); return; }
    case 33: { uint32_t v = mem_r16(a); set(c, rt, (uint32_t)(int32_t)(int16_t)v); return; }
    case 34: if (rt) { c->r[rt] = mem_lwl(a, t); if ((a & 3) == 3) c->t[rt] = rc_tag(a); } return;
    case 35: { uint32_t v = mem_r32(a); if (rt) { c->r[rt] = v; c->t[rt] = rc_tag(a); } return; }
    case 36: { uint32_t v = mem_r8(a); set(c, rt, v); return; }
    case 37: { uint32_t v = mem_r16(a); set(c, rt, v); return; }
    case 38: if (rt) { c->r[rt] = mem_lwr(a, t); if ((a & 3) == 0) c->t[rt] = rc_tag(a); } return;
    case 40: mem_w8(a, t); return;
    case 41: mem_w16(a, t); return;
    case 42: mem_swl(a, t); if ((a & 3) == 3) rc_tag_set(a, c->t[rt]); return;
    case 46: mem_swr(a, t); if ((a & 3) == 0) rc_tag_set(a, c->t[rt]); return;
    case 43: mem_w32(a, t); if (rt) rc_tag_set(a, c->t[rt]); return;
    case 50: gte_lwc2(c, (int)rt, a); return;
    case 58: mem_w32(a, gte_mfc2(c, (int)rt)); if (rt >= 12 && rt <= 15) rc_tag_set(a, gte_tag(c, (int)rt)); return;
    }
    recomp_invalid(c, pc, w);
}

static int is_jump(uint32_t w) {
    uint32_t op = OP(w);
    return (op >= 1 && op <= 7) || (op == 0 && (FN(w) == 8 || FN(w) == 9));
}
static int is_bios(uint32_t a) { a &= 0x1FFFFFFFu; return a < 0x10000u; }

/* Is there recompiled code that starts at pc? Then it runs, and pc is where it returned to. */
static int enter(Cpu *c, uint32_t *pc) {
    if (!is_bios(*pc) && !runtime_lookup(*pc)) return 0;
    recomp_call(c, *pc);
    *pc = c->r[31];
    return 1;
}

/* Run from pc, a function about to be called, until the game's program ends. */
void resume_run(Cpu *c, uint32_t pc) {
    void rc_hook_returned(Cpu *c, uint32_t pc);
    unsigned pending = 0;
    enter(c, &pc);
    for (;;) {
        rc_hook_returned(c, pc);
        if (!pc) return;                /* the return address the program started with */
        for (;;) {                      /* until something is called or returned from */
            uint32_t w = mem_r32(pc);
            pending++;
            if (!is_jump(w)) { simple(c, pc, w); pc += 4; continue; }
            uint32_t d = mem_r32(pc + 4), op = OP(w), s = c->r[RS(w)], t = c->r[RT(w)], ret = pc + 8;
            uint32_t to = op == 0 ? s : op <= 3 && op != 1 ? ((pc + 4) & 0xF0000000u) | ((w & 0x03FFFFFFu) << 2)
                                                           : pc + 4 + ((uint32_t)(int32_t)(int16_t)w << 2);
            pending++;
            RC_CYCLES(pending);
            pending = 0;
            int taken = 1, link = 0;
            switch (op) {
            case 0: if (FN(w) == 9) { link = 1; if (RD(w)) c->r[RD(w)] = ret; } break;
            case 1:
                taken = (RT(w) & 1) ? (int32_t)s >= 0 : (int32_t)s < 0;
                if ((RT(w) & 0x1E) == 0x10) { link = 1; c->r[31] = ret; }
                break;
            case 3: link = 1; c->r[31] = ret; break;
            case 4: taken = s == t; break;
            case 5: taken = s != t; break;
            case 6: taken = (int32_t)s <= 0; break;
            case 7: taken = (int32_t)s > 0; break;
            }
            if (is_jump(d)) recomp_invalid(c, pc + 4, d);
            simple(c, pc + 4, d);
            if (!taken) { pc = ret; continue; }
            if (link) { pc = to; enter(c, &pc); break; }
            if (op == 0) {                  /* jr */
                if (RS(w) == 31) { pc = to; break; }
                RC_CHECK();
                pc = to;
                if (enter(c, &pc)) break;
                continue;                   /* a jump table's label: stays here */
            }
            int back = to <= pc;            /* loops: let the hardware go on */
            if (back) RC_CHECK();
            pc = to;
            if ((back || op == 2) && enter(c, &pc)) break;
        }
    }
}
