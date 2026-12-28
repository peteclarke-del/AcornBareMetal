#ifndef BBC_CLOCK_H
#define BBC_CLOCK_H

/* Calendar arithmetic for the Master 128 clock, which holds local time, and
 * the record of where the board clock came from. No I/O: the platform layer
 * supplies the time. */

#include <stdint.h>

/* The machine's clock runs 2000 to 2099. */
#define BBC_CLOCK_MIN_YEAR 2000
#define BBC_CLOCK_MAX_YEAR 2099

/* f[] = { year, month 1-12, day 1-31, hour, minute, second } */
void bbc_clock_unix_to_civil(uint64_t unix_s, unsigned f[6]);

/* Returns 0 and the Unix time, or -1 for a field out of range or a year
 * outside 2000..2099. */
int bbc_clock_civil_to_unix(const unsigned f[6], uint64_t *unix_s);

/* How local time differs from UTC. */
typedef struct
{
    int minutes; /* fixed offset east of UTC, -720..840 */
    int uk;      /* 1: the UK rule; minutes is ignored */
} bbc_clock_tz_t;

#define BBC_TZ_MIN (-720)
#define BBC_TZ_MAX 840

/* Offset in minutes from UTC at the instant utc. The UK rule is GMT, with
 * BST (+60) from 01:00 UTC on the last Sunday of March to 01:00 UTC on the
 * last Sunday of October. */
int bbc_clock_offset_minutes(const bbc_clock_tz_t *tz, uint64_t utc);

/* Local time as seconds since 1970 (UTC seconds plus the offset). */
uint64_t bbc_clock_local(uint64_t utc, const bbc_clock_tz_t *tz);

/* The reverse: UTC seconds for a local time. In the hour that repeats when
 * summer time ends the later reading is taken. */
uint64_t bbc_clock_utc(uint64_t local, const bbc_clock_tz_t *tz);

/* Where the board clock came from. The state is read by the control port and
 * the menu and written by the network task, so the fields are accessed
 * atomically. Header only, so every build that reads it needs no extra file. */
typedef enum
{
    BBC_CLOCK_DEFAULT, /* nothing has set it */
    BBC_CLOCK_HAND,    /* set by hand, from the control port */
    BBC_CLOCK_NETWORK  /* set by SNTP */
} bbc_clock_source_t;

typedef struct
{
    int source;
    int pending; /* the network time has arrived and the machine clock is not corrected yet */
} bbc_clock_state_t;

static inline bbc_clock_source_t bbc_clock_source(const bbc_clock_state_t *c)
{
    return (bbc_clock_source_t)__atomic_load_n(&c->source, __ATOMIC_RELAXED);
}

/* Record a new source. A hand setting cancels a correction not yet applied. */
static inline void bbc_clock_note(bbc_clock_state_t *c, bbc_clock_source_t src)
{
    if (src == BBC_CLOCK_HAND)
        __atomic_store_n(&c->pending, 0, __ATOMIC_RELAXED);
    __atomic_store_n(&c->source, (int)src, __ATOMIC_RELEASE);
}

/* Record the network as the source unless the clock was set by hand.
 * Returns -1 if set by hand, 1 the first time the network sets it, else 0. */
static inline int bbc_clock_note_network(bbc_clock_state_t *c)
{
    int cur = __atomic_load_n(&c->source, __ATOMIC_RELAXED);

    do
    {
        if (cur == BBC_CLOCK_HAND)
            return -1;
        if (cur == BBC_CLOCK_NETWORK)
            return 0;
    } while (!__atomic_compare_exchange_n(&c->source, &cur, (int)BBC_CLOCK_NETWORK, 0, __ATOMIC_RELEASE,
                                          __ATOMIC_RELAXED));
    return 1;
}

static inline void bbc_clock_mark_pending(bbc_clock_state_t *c)
{
    __atomic_store_n(&c->pending, 1, __ATOMIC_RELEASE);
}

/* 1 once after bbc_clock_mark_pending, else 0. */
static inline int bbc_clock_take_pending(bbc_clock_state_t *c)
{
    if (!__atomic_load_n(&c->pending, __ATOMIC_RELAXED))
        return 0;
    return __atomic_exchange_n(&c->pending, 0, __ATOMIC_ACQUIRE);
}

/* The word used by the control port: "default", "hand" or "network". */
static inline const char *bbc_clock_source_name(bbc_clock_source_t s)
{
    return s == BBC_CLOCK_NETWORK ? "network" : s == BBC_CLOCK_HAND ? "hand" : "default";
}

/* The words used by the menu. */
static inline const char *bbc_clock_source_text(bbc_clock_source_t s)
{
    return s == BBC_CLOCK_NETWORK ? "network" : s == BBC_CLOCK_HAND ? "set by hand" : "default";
}

#endif
