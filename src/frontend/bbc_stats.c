#include "bbc_stats.h"

#include "format.h"

#include <stdarg.h>
#include <string.h>

/* Appends one formatted field; returns zero when it does not fit whole. */
static int put(char *out, size_t cap, size_t *len, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

static int put(char *out, size_t cap, size_t *len, const char *fmt, ...)
{
    char piece[96];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = bbc_vsnprintf(piece, sizeof(piece), fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof(piece) || *len + (size_t)n >= cap) {
        return 0;
    }
    memcpy(out + *len, piece, (size_t)n + 1u);
    *len += (size_t)n;
    return 1;
}

size_t bbc_stats_line(char *out, size_t cap, const bbc_stats_t *s)
{
    size_t len = 0;

    if (cap == 0) {
        return 0;
    }
    out[0] = '\0';
    (void)(put(out, cap, &len, "live: %u fields in %u ms", s->fields, s->window_ms) &&
           put(out, cap, &len, ", busiest %u.%02u ms", s->busiest_us / 1000u, s->busiest_us % 1000u / 10u) &&
           put(out, cap, &len, ", started up to %u.%02u ms late", s->late_us / 1000u, s->late_us % 1000u / 10u) &&
           put(out, cap, &len, ", %u resyncs", s->resyncs) &&
           put(out, cap, &len, ", %u audio underruns", s->underruns) &&
           put(out, cap, &len, ", Pi %u, ARM %u MHz, %u C%s", s->pi, s->mhz, s->celsius,
               s->throttled ? " (throttled)" : "") &&
           put(out, cap, &len, ", idle %u%%", s->idle_percent) &&
           (s->eco_mhz == 0 || put(out, cap, &len, ", eco %u MHz", s->eco_mhz)) &&
           put(out, cap, &len, ", cores idle %u/%u/%u%%", s->core_idle[0], s->core_idle[1], s->core_idle[2]) &&
           put(out, cap, &len, ", wakes %u/%u/%u", s->core_wakes[0], s->core_wakes[1], s->core_wakes[2]) &&
           (s->counter_mhz == 0 || put(out, cap, &len, ", counter %u MHz", s->counter_mhz)) &&
           (s->pages == 0 ||
            put(out, cap, &len, ", display %u swaps, %u shown twice, %u dropped, sync %u us",
                s->swaps, s->shown_twice, s->dropped, s->vsync_us)));
    return len;
}
