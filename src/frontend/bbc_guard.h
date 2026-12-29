/* Overrun guard: steps the CPU overclock down when the live loop keeps
 * falling behind, whatever the cost table said. A host override, a hot board
 * or a heavy title can overrun a rate the table allowed; left alone, a board
 * that cannot keep up starves its network and control port. */
#ifndef BBC_GUARD_H
#define BBC_GUARD_H

#include "bbc_speed.h"

/* A window of this many resyncs is bad. A lone SD stall gives one; a Pi 3B+
 * at 8x gave 28 a window. */
#define BBC_GUARD_BAD_RESYNCS 3u
/* Bad windows in a row that trigger a step down. */
#define BBC_GUARD_BAD_WINDOWS 2u
/* Windows ignored after a step so the new rate is judged on its own. */
#define BBC_GUARD_SETTLE_WINDOWS 2u

typedef struct {
    unsigned bad_windows;
    unsigned quiet_windows;
} bbc_guard_t;

void bbc_guard_init(bbc_guard_t *guard);

/* A window that was not judged (menu open, fast-forward): bad windows on
 * either side of it are not consecutive. */
void bbc_guard_skip(bbc_guard_t *guard);

/* Feed one statistics window: the resyncs it counted. Returns 1 when the
 * overclock should step down now. */
int bbc_guard_window(bbc_guard_t *guard, unsigned resyncs);

/* The rate to hold once it has stepped down: one ratio lower than the one in
 * force (8x to 4x, 4x to 2x, 2x to off). "ratio_now" is the ratio the machine
 * runs, which for max is the governor's. */
bbc_overclock_t bbc_guard_step(bbc_overclock_t rate, unsigned ratio_now);

#endif
