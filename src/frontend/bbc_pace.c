#include "bbc_pace.h"

void bbc_pace_init(bbc_pace_t *p)
{
    p->field_us = BBC_PACE_FIELD_US;
    p->period_us = BBC_PACE_FIELD_US;
    p->jitter_us = 0;
    p->credit = 0;
    p->have_last = 0;
    p->last_sync_us = 0;
    p->in_range = 0;
    p->out_range = 0;
    p->locked = 0;
    p->ignored = 0;
    p->measured = 0;
    p->coasted = 0;
    p->measured_us = 0;
    p->misfit = 0;
    p->remeasure = 0;
}

static unsigned absdiff(unsigned a, unsigned b)
{
    return a > b ? a - b : b - a;
}

static void note_range(bbc_pace_t *p)
{
    if (absdiff(p->period_us, p->field_us) <= BBC_PACE_TOLERANCE_US) {
        p->out_range = 0;
        if (p->in_range < BBC_PACE_LOCK_SYNCS) {
            p->in_range++;
        }
        if (p->in_range >= BBC_PACE_LOCK_SYNCS) {
            p->locked = 1;
        }
    } else {
        p->in_range = 0;
        if (++p->out_range >= BBC_PACE_UNLOCK_SYNCS) {
            p->locked = 0;
        }
    }
}

unsigned bbc_pace_sync(bbc_pace_t *p, uint64_t t_us)
{
    if (p->remeasure != 0u) {
        p->remeasure--;
    }
    if (p->have_last && t_us > p->measured_us) {
        uint64_t total = t_us - p->measured_us;
        uint64_t n = (uint64_t)p->coasted + 1u;
        uint64_t dt = (total + n / 2u) / n;

        if (p->measured == 0) {
            /* The first interval sets the scale whatever the rate. */
            if (n == 1u && dt >= BBC_PACE_MIN_US && dt <= BBC_PACE_MAX_US) {
                p->period_us = (unsigned)dt;
                p->measured = 1;
                p->misfit = 0;
                note_range(p);
            }
        } else if ((total + p->period_us / 2u) / p->period_us != n &&
                   (n != 1u || dt * 2u < p->period_us ||
                    dt * 2u > (uint64_t)p->period_us * 3u)) {
            /* Not the syncs counted: one was missed or the loop stood
             * still. A run of these is a display at another rate. */
            p->ignored++;
            if (++p->misfit >= BBC_PACE_MISFIT_SYNCS) {
                p->misfit = 0;
                p->measured = 0;
                p->locked = 0;
                p->in_range = 0;
                p->remeasure = BBC_PACE_REMEASURE_SYNCS;
            }
        } else {
            unsigned d = (unsigned)dt;

            p->misfit = 0;
            p->jitter_us = (p->jitter_us * 7u + absdiff(d, p->period_us)) / 8u;
            /* Each interval moves the estimate an eighth of the way. */
            p->period_us = (p->period_us * 7u + d) / 8u;
            p->measured++;
            note_range(p);
        }
    }
    p->have_last = 1;
    p->last_sync_us = t_us;
    p->measured_us = t_us;
    p->coasted = 0;
    return p->period_us;
}

int bbc_pace_locked(const bbc_pace_t *p)
{
    return p->locked;
}

bbc_pace_action_t bbc_pace_decide(bbc_pace_t *p)
{
    if (p->locked) {
        return BBC_PACE_RUN;
    }
    p->credit += (int)p->period_us;
    if (p->credit >= (int)p->field_us) {
        p->credit -= (int)p->field_us;
        /* A display slower than the field rate cannot run two fields in
         * one sync, so the surplus is not kept. */
        if (p->credit > (int)p->field_us) {
            p->credit = (int)p->field_us;
        }
        return BBC_PACE_RUN;
    }
    return BBC_PACE_REPEAT;
}

uint64_t bbc_pace_next_sync(const bbc_pace_t *p)
{
    return p->last_sync_us + p->period_us;
}

int bbc_pace_wait_due(const bbc_pace_t *p, uint64_t t_us)
{
    return (p->coasted + 1u >= BBC_PACE_RESYNC_SYNCS || p->remeasure != 0u) &&
           t_us + BBC_PACE_WAIT_MIN_US <= bbc_pace_next_sync(p);
}

uint64_t bbc_pace_wake_at(const bbc_pace_t *p, uint64_t t_us)
{
    uint64_t sync = bbc_pace_next_sync(p);
    uint64_t lead = BBC_PACE_WAIT_LEAD_US + 3u * (uint64_t)p->jitter_us;

    if ((p->coasted + 1u < BBC_PACE_RESYNC_SYNCS && p->remeasure == 0u) ||
        t_us + lead > sync) {
        return sync;
    }
    return sync - lead;
}

void bbc_pace_coast(bbc_pace_t *p)
{
    p->last_sync_us += p->period_us;
    p->coasted++;
}

int bbc_pace_usable(const bbc_pace_t *p)
{
    return p->measured != 0 && p->period_us >= BBC_PACE_MIN_US &&
           p->period_us <= BBC_PACE_MAX_US;
}

int bbc_pace_fresh(const bbc_pace_t *p, uint64_t t_us)
{
    return t_us < p->last_sync_us + 3u * (uint64_t)p->period_us;
}

int bbc_pace_late(const bbc_pace_t *p, uint64_t t_us)
{
    return bbc_pace_fresh(p, t_us) && t_us >= p->last_sync_us + p->period_us;
}
