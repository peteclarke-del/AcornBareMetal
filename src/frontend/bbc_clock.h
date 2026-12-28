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

#endif
