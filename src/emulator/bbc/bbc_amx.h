#ifndef BBC_AMX_H
#define BBC_AMX_H

#include <stdint.h>

/* AMX mouse on the user port. Each count is a low pulse on the axis clock
 * (CB1 for X, CB2 for Y) with the direction on a Port B pin (PB0 for X, PB2
 * for Y): high for right and for up, low for left and for down, valid while
 * the clock is low. Counts are taken as on a screen, positive right and
 * down. The buttons read low on PB5 (left), PB6 (middle) and PB7
 * (right).
 *
 * The device is a plain state machine. The caller polls it with the pending
 * CB1/CB2 interrupt flags and applies the clock levels it reports. */

#define BBC_AMX_PB_X 0x01u
#define BBC_AMX_PB_Y 0x04u
#define BBC_AMX_BTN_LEFT 0x01u
#define BBC_AMX_BTN_MIDDLE 0x02u
#define BBC_AMX_BTN_RIGHT 0x04u
#define BBC_AMX_QUEUE_MAX 4096

#define BBC_AMX_STEP_X 0x01u
#define BBC_AMX_STEP_Y 0x02u

typedef struct {
    int dx, dy;         /* counts not yet delivered */
    uint8_t buttons;    /* BBC_AMX_BTN_* bits, set while pressed */
    uint8_t cb1, cb2;   /* axis clock levels */
    uint8_t portb;      /* the levels the device drives on PB */
} bbc_amx_t;

void bbc_amx_init(bbc_amx_t *a);
/* Drops pending counts and clock phase; the buttons stay as they are. */
void bbc_amx_reset(bbc_amx_t *a);
void bbc_amx_move(bbc_amx_t *a, int dx, int dy);
void bbc_amx_buttons(bbc_amx_t *a, uint8_t mask);
/* Moves each axis clock on one phase: a new pulse starts only when the
 * interrupt flag is clear and counts wait. Returns BBC_AMX_STEP_X and
 * BBC_AMX_STEP_Y for the clocks that changed; cb1, cb2 and portb hold the
 * new levels. */
unsigned bbc_amx_poll(bbc_amx_t *a, int cb1_pending, int cb2_pending);
uint8_t bbc_amx_port_b(const bbc_amx_t *a);

#endif
