/* The controller port (SIO0, 1F801040-1F80104E): a DualShock on port 1, nothing on port 2.
 *
 * Games that read the pad through the BIOS (InitPad/StartPad, as Armored Core does) never
 * get here: bios.c fills their buffers at vblank. Project Phantasma's library talks to the
 * port itself: it selects a port, sends a byte, reads the reply and waits for the device's
 * acknowledge interrupt (IRQ 7) before sending the next one.
 *
 * Pad: 01 -> FF, 42 -> its ID, 00 -> 5A, then the data (no acknowledge after the last byte):
 * buttons low, high and, in analog mode (ID 73 instead of 41), the sticks. Memory cards
 * (81 ...) are left to the BIOS calls (memcard.c), so the port answers them as empty.
 *
 * DualShock: 43 with 01 enters its settings (ID F3, 6 bytes of data), where 45 tells what it
 * is, 44 sets the mode and 4D says which bytes sent with 42 drive the motors: 00 the small
 * one (on or off), 01 the large one (0-255). Phantasma and Master of Arena look for all this
 * and then shake the pad themselves; the first Armored Core is from before the DualShock. */
#include "hw.h"
#include "state.h"
#include <string.h>

uint16_t host_pad_buttons(int port);   /* active-low button bits (host.c) */

#define BYTE_TIME 1100u   /* system clock cycles for one byte at the usual rate (baud 0x88) */
#define ACK_DELAY 120u    /* then the device pulls /ACK */
#define IDLE 100          /* step: nothing more to say until selected again */
#define ACK_PULSE 100u    /* for this long */

static uint16_t ctrl, mode, baud = 0x88;
static uint8_t rx;
static int rx_full, irq_req, step, ack_pending;
static uint64_t ack_end;   /* /ACK is held low (status bit 7) until then */

static int port2(void) { return (ctrl >> 13) & 1; }
static int selected(void) { return (ctrl >> 1) & 1; }

static struct {
    int config, analog;
    uint8_t map[6];                  /* 4D: what each byte sent drives (FF: nothing) */
    uint8_t cmd, in[6], out[6];      /* the exchange going on */
    int len;                         /* its data bytes */
    uint8_t motor[2];                /* small (0 or 1), large (0-255) */
    int found;
} ds = { .analog = 1, .map = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF} };

/* A command begins: its reply's data. Returns the ID, 0 for a command it does not know. */
static uint8_t pad_begin(uint8_t cmd) {
    ds.cmd = cmd;
    memset(ds.out, 0, sizeof ds.out);
    if (!ds.config && cmd != 0x42 && cmd != 0x43) return 0;
    if (cmd == 0x42 || (cmd == 0x43 && !ds.config)) {
        uint16_t b = host_pad_buttons(0);
        ds.out[0] = (uint8_t)b; ds.out[1] = (uint8_t)(b >> 8);
        ds.out[2] = ds.out[3] = ds.out[4] = ds.out[5] = 0x80;   /* sticks: at rest (they press buttons, input.c) */
    }
    switch (cmd) {
    case 0x45: ds.out[0] = 1; ds.out[1] = 2; ds.out[2] = (uint8_t)ds.analog; ds.out[3] = 2; ds.out[4] = 1; break;
    case 0x47: ds.out[2] = 2; ds.out[4] = 1; break;
    case 0x4D: memcpy(ds.out, ds.map, 6); break;
    }
    ds.len = ds.config || ds.analog ? 6 : 2;
    return ds.config ? 0xF3 : ds.analog ? 0x73 : 0x41;
}

/* Byte i of the data: what was sent, and the reply. */
static uint8_t pad_data(int i, uint8_t tx) {
    ds.in[i] = tx;
    if (i == 0 && ds.cmd == 0x46) {  /* descriptions of the motors, in two halves */
        static const uint8_t half[2][6] = {{0, 0, 1, 2, 0, 0x0A}, {0, 0, 1, 1, 1, 0x14}};
        memcpy(ds.out, half[tx & 1], 6);
    }
    if (i == 0 && ds.cmd == 0x4C) ds.out[3] = tx ? 7 : 4;
    return ds.out[i];
}

static void pad_end(void) {
    switch (ds.cmd) {
    case 0x42: {
        int was = ds.motor[0] | ds.motor[1] << 8;
        for (int i = 0; i < ds.len; i++) {
            if (ds.map[i] == 0) ds.motor[0] = ds.in[i] & 1;
            else if (ds.map[i] == 1) ds.motor[1] = ds.in[i];
        }
        if (was != (ds.motor[0] | ds.motor[1] << 8)) { TRACE("[pad] motors %d %d\n", ds.motor[0], ds.motor[1]); }
        break;
    }
    case 0x43: ds.config = ds.in[0] == 1; break;
    case 0x44: if (ds.in[0] < 2) ds.analog = ds.in[0]; break;
    case 0x4D:
        memcpy(ds.map, ds.in, 6);
        if (!ds.found++) fprintf(stderr, "[pad] the game uses the DualShock's motors\n");
        break;
    }
}

/* What the game wants the motors to do: small 0 or 1, large 0-255. */
int sio_motors(int *small, int *large) {      /* 0: this game has no vibration */
    *small = ds.motor[0]; *large = ds.motor[1];
    return ds.found;
}

/* The selected device's reply to one byte, and whether it acknowledges. */
static uint8_t exchange(uint8_t tx, int *ack) {
    *ack = 0;
    if (port2() || !selected()) return 0xFF;
    switch (step) {
    case 0:
        if (tx != 0x01) { step = IDLE; return 0xFF; }   /* memory card or other: not here */
        step = 1; *ack = 1; return 0xFF;
    case 1: {
        uint8_t id = pad_begin(tx);
        if (!id) { step = IDLE; return 0xFF; }
        step = 2; *ack = 1; return id;
    }
    case 2: step = 3; *ack = 1; return 0x5A;
    case IDLE: return 0xFF;
    default: {
        int i = step - 3;
        uint8_t v = pad_data(i, tx);
        if (i + 1 < ds.len) { step++; *ack = 1; }
        else { step = IDLE; pad_end(); }
        return v;
    }
    }
}

void sio_event(void) {
    if (!ack_pending) return;
    ack_pending = 0;
    irq_req = 1;
    ack_end = sys_now() + ACK_PULSE;
    if (ctrl & 0x1000) irq_raise(IRQ_PAD);   /* acknowledge interrupt enabled */
}

/* The word at a & ~3 (io.c picks the byte or halfword asked for). */
uint32_t sio_read(uint32_t a) {
    switch (a & 0xC) {
    case 0x0: {
        uint8_t v = rx_full ? rx : 0xFF;
        if ((a & 3) == 0) rx_full = 0;
        return v;
    }
    case 0x4:   /* TX ready (both), RX not empty, /ACK, IRQ */
        return 0x5u | (rx_full ? 0x2u : 0) | (sys_now() < ack_end ? 0x80u : 0) | (irq_req ? 0x200u : 0);
    case 0x8: return mode | (uint32_t)ctrl << 16;
    case 0xC: return (uint32_t)baud << 16;
    }
    return 0;
}

void sio_write(uint32_t a, uint32_t v) {
    switch (a & 0xF) {
    case 0x0: {
        int ack;
        rx = exchange((uint8_t)v, &ack);
        rx_full = 1;
        if (ack) {
            ack_pending = 1;
            sched_set(EV_SIO, sys_now() + BYTE_TIME + ACK_DELAY);
        }
        break;
    }
    case 0x8: mode = (uint16_t)v; break;
    case 0xA:
        if (v & 0x40) {   /* reset */
            ctrl = 0; rx_full = 0; irq_req = 0; ack_pending = 0; step = 0;
            sched_clear(EV_SIO);
            break;
        }
        if (v & 0x10) irq_req = 0;   /* acknowledge the interrupt */
        if (!(v & 2) || ((v ^ ctrl) & 0x2000)) step = 0;   /* deselected or other port: next command */
        ctrl = (uint16_t)(v & ~0x50u);
        break;
    case 0xE: baud = (uint16_t)v; break;
    }
}

void sio_state(void) { ST(ctrl); ST(mode); ST(baud); ST(rx); ST(rx_full); ST(irq_req); ST(step); ST(ack_pending); ST(ack_end); ST(ds); }
