#include "bbc_guard.h"

void bbc_guard_init(bbc_guard_t *guard)
{
    guard->bad_windows = 0u;
    guard->quiet_windows = 0u;
}

void bbc_guard_skip(bbc_guard_t *guard)
{
    guard->bad_windows = 0u;
}

int bbc_guard_window(bbc_guard_t *guard, unsigned resyncs)
{
    if (guard->quiet_windows != 0u)
    {
        guard->quiet_windows--;
        guard->bad_windows = 0u;
        return 0;
    }
    if (resyncs < BBC_GUARD_BAD_RESYNCS)
    {
        guard->bad_windows = 0u;
        return 0;
    }
    if (++guard->bad_windows < BBC_GUARD_BAD_WINDOWS)
    {
        return 0;
    }
    guard->bad_windows = 0u;
    guard->quiet_windows = BBC_GUARD_SETTLE_WINDOWS;
    return 1;
}

bbc_overclock_t bbc_guard_step(bbc_overclock_t rate, unsigned ratio_now)
{
    unsigned ratio = rate == BBC_OVERCLOCK_MAX ? ratio_now
                                               : bbc_overclock_ratio(rate);

    if (ratio >= 8u)
    {
        return BBC_OVERCLOCK_4X;
    }
    return ratio >= 4u ? BBC_OVERCLOCK_2X : BBC_OVERCLOCK_OFF;
}
