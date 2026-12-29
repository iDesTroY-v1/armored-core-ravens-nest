/* Save states (state.c). Every part of the console hands its variables to state_io, which
 * writes them to a state, reads them back, or only counts them (to check a file before
 * anything is changed). The same list serves all three, so the order never differs. */
#pragma once
struct Cpu;
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void state_io(void *p, size_t n);
uint32_t state_u32(uint32_t v);         /* a length: v when saving, the file's otherwise */
int state_loading(void);                /* really reading, not counting */
#define ST(x) state_io(&(x), sizeof(x))

/* the parts, in order */
void runtime_state(void); void sched_state(void); void bios_state(void); void io_state(void); void dma_state(void);
void gpu_state(void); void gte_state(void); void mdec_state(void); void cdrom_state(void); void spu_state(void);
void sio_state(void); void memcard_state(void); void aim_state(void);

/* Slots of the game running. Slot 0 is the quick one (F5, F9). */
#define STATE_SLOTS 9
#define STATE_TW 160
#define STATE_TH 120
typedef struct { int used; long long time; uint32_t rgba[STATE_TW * STATE_TH]; } StateInfo;
void state_folder(const char *dir);     /* the game's save folder */
int state_info(int slot, StateInfo *out);
void state_save(int slot);              /* done at the next point where it can be, soon after */
void state_load(int slot);              /* done after this video frame */
void state_delete(int slot);
int state_changes(void);                /* goes up when a slot changed */

/* The game's place in its program */
extern int g_state_want;                /* runtime.c: a state is to be saved: call state_point */
void state_point(struct Cpu *c, uint32_t pc);   /* the game is about to go to pc, registers in c */
void state_vblank(void);                /* once a video frame, outside everything: loads */
int host_picture(uint32_t *rgba, int w, int h);   /* host.c: the picture shown now, made small */
void overlay_toast(const char *text);   /* overlay.cpp: a line shown for a moment */
void overlay_toast_draw(void);

/* Carrying a pilot over from an earlier game's cards (memcard.c) */
typedef struct { char game[32], name[70], letter; int sorties, card, here; } MemcardPilot;   /* sorties -1: no pilot, see name; here: 1 copied already, 2 an older copy */
void memcard_earlier(const char *title, const char *volume, const char *dir);
int memcard_has_earlier(void);
int memcard_pilots(MemcardPilot *out, int max);
int memcard_carry(int i, int bring);

int state_test(const char *spec, int load);   /* tests: FRAME:FILE */
#ifdef __cplusplus
}
#endif
