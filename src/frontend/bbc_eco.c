#include "bbc_eco.h"

void bbc_eco_init(bbc_eco_t *eco)
{
    eco->lower_windows = 0;
}

/* The lowest step at which a field of busiest_us at mhz stays within pct
 * percent of budget_us. */
static unsigned step_for(unsigned mhz, unsigned busiest_us, unsigned budget_us,
                         unsigned pct, unsigned min_mhz, unsigned max_mhz,
                         unsigned step_mhz)
{
    unsigned long long need = (unsigned long long)mhz * busiest_us * 100u;
    unsigned long long room = (unsigned long long)budget_us * pct;
    unsigned long long want = (need + room - 1u) / room;
    unsigned steps;

    if (want >= max_mhz) {
        return max_mhz;
    }
    if (want <= min_mhz) {
        return min_mhz;
    }
    steps = (unsigned)((want - min_mhz + step_mhz - 1u) / step_mhz);
    want = min_mhz + (unsigned long long)steps * step_mhz;
    return want > max_mhz ? max_mhz : (unsigned)want;
}

unsigned bbc_eco_next(bbc_eco_t *eco, unsigned mhz, unsigned busiest_us,
                      unsigned budget_us, unsigned min_mhz, unsigned max_mhz,
                      unsigned step_mhz)
{
    unsigned target;

    if (busiest_us == 0 || budget_us == 0 || step_mhz == 0 || max_mhz < min_mhz ||
        mhz == 0) {
        return mhz;
    }
    if (mhz < min_mhz) {
        mhz = min_mhz;
    }
    if (mhz > max_mhz) {
        mhz = max_mhz;
    }
    if ((unsigned long long)busiest_us * 100u >
        (unsigned long long)budget_us * BBC_ECO_RAISE_PCT) {
        eco->lower_windows = 0;
        target = step_for(mhz, busiest_us, budget_us, BBC_ECO_TARGET_PCT,
                          min_mhz, max_mhz, step_mhz);
        return target > mhz ? target : mhz;
    }
    target = step_for(mhz, busiest_us, budget_us, BBC_ECO_TARGET_PCT, min_mhz,
                      max_mhz, step_mhz);
    if (target >= mhz) {
        /* Between the target and the raise level: stay. */
        eco->lower_windows = 0;
        return mhz;
    }
    if (++eco->lower_windows < BBC_ECO_HOLD_WINDOWS) {
        return mhz;
    }
    eco->lower_windows = 0;
    return target;
}
