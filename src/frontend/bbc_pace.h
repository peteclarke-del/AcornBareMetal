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
/* The firmware's wait for a sync must be entered this long before the sync:
 * entered later it can return a period late (2 ms of lead still lost one
 * wait in fifty on a Pi 3B+; 4 ms lost none). The loop wakes WAIT_LEAD before
 * the sync and enters the wait only with WAIT_MIN in hand. */
#define BBC_PACE_WAIT_LEAD_US 4000u
#define BBC_PACE_WAIT_MIN_US 3000u
/* The sync is waited for once in this many; the others are timed from the
 * measured period, which costs no busy wait. */
#define BBC_PACE_RESYNC_SYNCS 16u
/* Unusable intervals in a row before the period is measured afresh, and the
 * syncs waited for one after another to do it. */
#define BBC_PACE_MISFIT_SYNCS 8u
#define BBC_PACE_REMEASURE_SYNCS 24u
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
    /* The last sync that was waited for, which the next interval is
     * measured from; last_sync_us moves on with each timed sync. */
    uint64_t measured_us;
    unsigned in_range;
    unsigned out_range;
    int locked;
    unsigned ignored;
    unsigned measured;
    /* Syncs taken on the timer since one was waited for. */
    unsigned coasted;
    /* Waited syncs in a row whose interval did not fit the count. */
    unsigned misfit;
    /* Syncs still to be waited for one after another, to measure afresh. */
    unsigned remeasure;
} bbc_pace_t;

typedef enum
{
    BBC_PACE_RUN = 0,
    BBC_PACE_REPEAT = 1
} bbc_pace_action_t;

void bbc_pace_init(bbc_pace_t *p);

/* Feed the time of a vertical sync. The first interval sets the period when
 * it is within BBC_PACE_MIN_US..MAX_US. After that the interval since the
 * last sync fed is divided among the syncs it spans, counting those timed in
 * between; one that is not that many periods long (a sync was missed, or the
 * loop stood still) is not used. BBC_PACE_MISFIT_SYNCS of those in a row
 * mean the rate has changed, and the period is measured afresh from syncs
 * waited for one after another. Returns the period now in use. */
unsigned bbc_pace_sync(bbc_pace_t *p, uint64_t t_us);

int bbc_pace_locked(const bbc_pace_t *p);

/* What to do for the sync about to be shown: run a new field or repeat. */
bbc_pace_action_t bbc_pace_decide(bbc_pace_t *p);

/* The predicted time of the next sync. */
uint64_t bbc_pace_next_sync(const bbc_pace_t *p);

/* Whether the next sync should be waited for and not timed: one is due and
 * at t_us there is still the lead the wait needs. */
int bbc_pace_wait_due(const bbc_pace_t *p, uint64_t t_us);

/* When the loop should stop sleeping for the next sync: early by the lead
 * and three jitters when the sync is to be waited for, else at the sync. */
uint64_t bbc_pace_wake_at(const bbc_pace_t *p, uint64_t t_us);

/* Take the next sync as having come at its predicted time. */
void bbc_pace_coast(bbc_pace_t *p);

/* Whether a period has been measured and is in the supported range. */
int bbc_pace_usable(const bbc_pace_t *p);

/* Whether the last sync is recent enough to plan from: not after passes
 * that were paced by a timer. */
int bbc_pace_fresh(const bbc_pace_t *p, uint64_t t_us);

/* Whether a field finished at t_us missed the sync it was meant for: a
 * fresh sync is more than a period old. */
int bbc_pace_late(const bbc_pace_t *p, uint64_t t_us);

#endif
