#ifndef BBC_ECO_H
#define BBC_ECO_H

/* Choosing the ARM clock for the load.
 *
 * Each statistics window reports the busiest field's time at the clock that
 * ran it. The emulation is taken to cost the same number of cycles at any
 * clock, so the busy time at another clock scales with the ratio; memory
 * stalls do not shrink with the clock, which makes the estimate high, never
 * low. The clock is the lowest step at which the busiest field would use at
 * most BBC_ECO_TARGET_PCT of the field time. It rises at once when the
 * busiest field passes BBC_ECO_RAISE_PCT and falls only after
 * BBC_ECO_HOLD_WINDOWS windows in a row that allow a lower step. */

#ifdef __cplusplus
extern "C" {
#endif

#define BBC_ECO_TARGET_PCT 60u
#define BBC_ECO_RAISE_PCT 70u
#define BBC_ECO_HOLD_WINDOWS 3u

typedef struct
{
    unsigned lower_windows; /* windows in a row that allowed a lower step */
} bbc_eco_t;

void bbc_eco_init(bbc_eco_t *eco);

/* The clock to run the next window at. mhz is the clock the window ran at,
 * busiest_us its worst field time, budget_us the field time. Steps are
 * multiples of step_mhz from min_mhz up to max_mhz. A busiest time of zero
 * (no reading) keeps the clock. */
unsigned bbc_eco_next(bbc_eco_t *eco, unsigned mhz, unsigned busiest_us,
                      unsigned budget_us, unsigned min_mhz, unsigned max_mhz,
                      unsigned step_mhz);

#ifdef __cplusplus
}
#endif

#endif
