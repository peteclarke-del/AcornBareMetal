#ifndef BBC_STATS_H
#define BBC_STATS_H

/* The live loop's periodic statistics line. */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A buffer that holds the longest line, with every value at its largest. */
#define BBC_STATS_LINE_MAX 320u

typedef struct
{
    unsigned fields;
    unsigned window_ms;
    unsigned busiest_us;      /* worst field busy time */
    unsigned late_us;         /* worst field start delay */
    unsigned resyncs;
    unsigned underruns;
    unsigned pi;              /* board generation */
    unsigned mhz;
    unsigned celsius;
    int throttled;
    unsigned idle_percent;    /* core 0 */
    unsigned core_idle[3];    /* cores 1 to 3, percent */
    unsigned core_wakes[3];   /* cores 1 to 3, wakes from sleep this window */
    unsigned eco_mhz;         /* clock the automatic mode asks for, 0 when off */
    unsigned counter_mhz;     /* sleep counter rate when off nominal, else 0 */
} bbc_stats_t;

/* Formats the line into out (NUL-terminated, at most cap - 1 characters)
 * and returns its length. A line that does not fit is cut after a whole
 * field, never inside one. */
size_t bbc_stats_line(char *out, size_t cap, const bbc_stats_t *s);

#ifdef __cplusplus
}
#endif

#endif
