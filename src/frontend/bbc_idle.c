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

uint64_t bbc_counter_hz(uint64_t ticks, uint64_t us)
{
    if (us == 0) {
        return 0;
    }
    return ticks * 1000000u / us;
}

uint64_t bbc_counter_choose_hz(uint64_t measured_hz, uint64_t nominal_hz)
{
    uint64_t diff;

    if (measured_hz < 1000000u || measured_hz > 1000000000u) {
        return nominal_hz;
    }
    if (nominal_hz == 0) {
        return measured_hz;
    }
    diff = measured_hz > nominal_hz ? measured_hz - nominal_hz : nominal_hz - measured_hz;
    return diff * 50u > nominal_hz ? measured_hz : nominal_hz;
}

unsigned bbc_idle_ticks_percent(uint64_t slept_ticks, uint64_t window_ticks)
{
    if (window_ticks == 0) {
        return 0;
    }
    if (slept_ticks >= window_ticks) {
        return 100;
    }
    return (unsigned)(slept_ticks * 100u / window_ticks);
}
