#include "bbc_guard.h"

void bbc_guard_init(bbc_guard_t *guard)
{
    guard->bad_windows = 0u;
    guard->slow_windows = 0u;
    guard->quiet_windows = 0u;
}

void bbc_guard_skip(bbc_guard_t *guard)
{
    guard->bad_windows = 0u;
    guard->slow_windows = 0u;
}

int bbc_guard_window(bbc_guard_t *guard, unsigned resyncs, unsigned busiest_us)
{
    int bad = resyncs >= BBC_GUARD_BAD_RESYNCS;
    int slow = busiest_us > BBC_GUARD_SLOW_US;

    if (guard->quiet_windows != 0u)
    {
        guard->quiet_windows--;
        bad = 0;
        slow = 0;
    }
    guard->bad_windows = bad ? guard->bad_windows + 1u : 0u;
    guard->slow_windows = slow ? guard->slow_windows + 1u : 0u;
    if (guard->bad_windows < BBC_GUARD_BAD_WINDOWS &&
        guard->slow_windows < BBC_GUARD_SLOW_WINDOWS)
    {
        return 0;
    }
    guard->bad_windows = 0u;
    guard->slow_windows = 0u;
    guard->quiet_windows = BBC_GUARD_SETTLE_WINDOWS;
    return 1;
}

int bbc_guard_judge(bbc_guard_t *guard, int judged, unsigned resyncs, unsigned busiest_us)
{
    if (!judged)
    {
        bbc_guard_skip(guard);
        return 0;
    }
    return bbc_guard_window(guard, resyncs, busiest_us);
}

bbc_overclock_t bbc_guard_step(bbc_overclock_t rate, unsigned ratio_now)
{
    unsigned ratio = rate == BBC_OVERCLOCK_MAX ? ratio_now
                                               : bbc_overclock_ratio(rate);

    /* The steps are powers of two in enum order, so one down is half the
     * ratio; 2x goes to off. A ratio between two steps drops to the one
     * below it. */
    return ratio <= 2u ? BBC_OVERCLOCK_OFF
                       : (bbc_overclock_t)(31 - __builtin_clz(ratio) - 1);
}
