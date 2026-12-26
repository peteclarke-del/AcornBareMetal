#ifndef BBC_IDLE_H
#define BBC_IDLE_H

/* Waiting for the next field without spinning.
 *
 * The live loop sleeps (wait for interrupt) until a wake timer, then spins
 * the last stretch so the field starts as punctually as it would from a
 * pure spin. bbc_idle_plan says which. The accumulator counts the time
 * actually spent asleep, for the "idle N%" figure in the statistics line. */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    BBC_IDLE_DONE,  /* the deadline has passed */
    BBC_IDLE_SPIN,  /* too close to sleep: poll until the deadline */
    BBC_IDLE_SLEEP  /* sleep until wake_us, then plan again */
} bbc_idle_action_t;

typedef struct
{
    bbc_idle_action_t action;
    uint64_t wake_us;
} bbc_idle_plan_t;

/* margin_us is the stretch before the deadline that is spun, not slept.
 * wake_timer is zero when the timer is not usable: then only the periodic
 * tick (tick_us apart, next one at tick_next_us) can end a sleep, and the
 * plan sleeps only when that tick falls before the spin margin. */
bbc_idle_plan_t bbc_idle_plan(uint64_t now_us, uint64_t deadline_us,
                              uint32_t margin_us, int wake_timer,
                              uint64_t tick_next_us);

typedef struct
{
    uint64_t slept_us;
} bbc_idle_t;

void bbc_idle_reset(bbc_idle_t *idle);
void bbc_idle_add_sleep(bbc_idle_t *idle, uint64_t before_us, uint64_t after_us);
/* Whole percent of window_us spent asleep, 0 to 100. */
unsigned bbc_idle_percent(const bbc_idle_t *idle, uint64_t window_us);

#ifdef __cplusplus
}
#endif

#endif
