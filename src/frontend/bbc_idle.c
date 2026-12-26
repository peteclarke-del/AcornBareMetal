#include "bbc_idle.h"

bbc_idle_plan_t bbc_idle_plan(uint64_t now_us, uint64_t deadline_us,
                              uint32_t margin_us, int wake_timer,
                              uint64_t tick_next_us)
{
    bbc_idle_plan_t plan = {BBC_IDLE_DONE, 0};
    uint64_t wake;

    if (now_us >= deadline_us) {
        return plan;
    }
    plan.action = BBC_IDLE_SPIN;
    if (deadline_us - now_us <= margin_us) {
        return plan;
    }
    wake = deadline_us - margin_us;
    if (!wake_timer) {
        /* Only the periodic tick is certain to wake the core. */
        if (tick_next_us <= now_us || tick_next_us > wake) {
            return plan;
        }
        wake = tick_next_us;
    }
    plan.action = BBC_IDLE_SLEEP;
    plan.wake_us = wake;
    return plan;
}

void bbc_idle_reset(bbc_idle_t *idle)
{
    idle->slept_us = 0;
}

void bbc_idle_add_sleep(bbc_idle_t *idle, uint64_t before_us, uint64_t after_us)
{
    if (after_us > before_us) {
        idle->slept_us += after_us - before_us;
    }
}

unsigned bbc_idle_percent(const bbc_idle_t *idle, uint64_t window_us)
{
    if (window_us == 0) {
        return 0;
    }
    if (idle->slept_us >= window_us) {
        return 100;
    }
    return (unsigned)(idle->slept_us * 100u / window_us);
}
