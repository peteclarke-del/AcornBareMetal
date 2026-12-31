#ifndef BBC_PACE_H
#define BBC_PACE_H

/* Pacing of emulated fields by the display's vertical sync.
 *
 * The live loop feeds the pacer the time of each vertical sync and asks, for
 * each sync, whether a new field should be emulated (run) or the last one
 * shown again (repeat). On a display within 0.5% of 50 Hz the pacer is
 * locked and every sync runs a field, so the display is the emulation's
 * clock. On any other rate it repeats or drops whole fields at even spacing:
 * five in six at 60 Hz, three in four at 75 Hz. */

#include <stdint.h>

#define BBC_PACE_FIELD_US 20000u
/* A period within this many microseconds of the field time counts as 50 Hz. */
#define BBC_PACE_TOLERANCE_US 100u
#define BBC_PACE_LOCK_SYNCS 16u
#define BBC_PACE_UNLOCK_SYNCS 4u
#define BBC_PACE_GUARD_MIN_US 600u
/* Sync periods the pacer works with: 25 Hz to 250 Hz. A display outside
 * them is not used for pacing. */
#define BBC_PACE_MIN_US 4000u
#define BBC_PACE_MAX_US 40000u

typedef struct
{
    unsigned field_us;
    /* Measured sync to sync time, microseconds; the field time until two
     * syncs have been seen. */
    unsigned period_us;
    unsigned jitter_us;
    int credit;
    int have_last;
    uint64_t last_sync_us;
    unsigned in_range;
    unsigned out_range;
    int locked;
    unsigned ignored;
    unsigned measured;
} bbc_pace_t;

typedef enum
{
    BBC_PACE_RUN = 0,
    BBC_PACE_REPEAT = 1
} bbc_pace_action_t;

void bbc_pace_init(bbc_pace_t *p);

/* Feed the time of a vertical sync. The first interval sets the period when
 * it is within BBC_PACE_MIN_US..MAX_US; after that an interval over 1.5
 * periods (a missed sync) or under half a period is not used for the
 * measurement. Returns the period now in use. */
unsigned bbc_pace_sync(bbc_pace_t *p, uint64_t t_us);

int bbc_pace_locked(const bbc_pace_t *p);

/* What to do for the sync about to be shown: run a new field or repeat. */
bbc_pace_action_t bbc_pace_decide(bbc_pace_t *p);

/* The time at which to ask for the page swap so that it lands on the next
 * sync: the predicted sync minus a guard of three jitters, at least 600 us. */
uint64_t bbc_pace_request_at(const bbc_pace_t *p);

/* Whether a period has been measured and is in the supported range. */
int bbc_pace_usable(const bbc_pace_t *p);

/* Whether the last sync is recent enough to plan from: not after passes
 * that were paced by a timer. */
int bbc_pace_fresh(const bbc_pace_t *p, uint64_t t_us);

/* Whether a field finished at t_us missed the sync it was meant for: a
 * fresh sync is more than a period old. */
int bbc_pace_late(const bbc_pace_t *p, uint64_t t_us);

#endif
