/* Unit tests for the statistics line: the longest line fits whole. */
#include "bbc_stats.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static bbc_stats_t longest(void)
{
    bbc_stats_t s;

    s.fields = UINT_MAX;
    s.window_ms = UINT_MAX;
    s.busiest_us = UINT_MAX;
    s.late_us = UINT_MAX;
    s.resyncs = UINT_MAX;
    s.underruns = UINT_MAX;
    s.pi = 5;
    s.mhz = 2400;
    s.celsius = 100;
    s.throttled = 1;
    s.idle_percent = 100;
    s.core_idle[0] = 100;
    s.core_idle[1] = 100;
    s.core_idle[2] = 100;
    for (int i = 0; i < 3; i++) {
        s.core_wakes[i] = UINT_MAX;
    }
    s.eco_mhz = UINT_MAX;
    s.counter_mhz = UINT_MAX;
    s.pages = 2;
    s.swaps = UINT_MAX;
    s.shown_twice = UINT_MAX;
    s.dropped = UINT_MAX;
    s.vsync_us = UINT_MAX;
    return s;
}

static void test_typical(void)
{
    bbc_stats_t s = {250, 5000, 5530, 0, 0, 0, 4, 1500, 74, 0, 70, {50, 50, 50}, {0, 0, 0}, 0, 0, 0, 0, 0, 0, 0};
    char line[BBC_STATS_LINE_MAX];
    size_t n = bbc_stats_line(line, sizeof(line), &s);

    CHECK(n == strlen(line));
    CHECK(strcmp(line, "live: 250 fields in 5000 ms, busiest 5.53 ms, started up to 0.00 ms late, "
                       "0 resyncs, 0 audio underruns, Pi 4, ARM 1500 MHz, 74 C, idle 70%, "
                       "cores idle 50/50/50%, wakes 0/0/0") == 0);
    s.counter_mhz = 27;
    s.core_wakes[1] = 12;
    bbc_stats_line(line, sizeof(line), &s);
    CHECK(strstr(line, "wakes 0/12/0, counter 27 MHz") != NULL);
    s.eco_mhz = 900;
    bbc_stats_line(line, sizeof(line), &s);
    CHECK(strstr(line, "idle 70%, eco 900 MHz, cores idle") != NULL);
    CHECK(strstr(line, "display") == NULL);
    s.pages = 2;
    s.swaps = 250;
    s.shown_twice = 0;
    s.dropped = 1;
    s.vsync_us = 20000;
    bbc_stats_line(line, sizeof(line), &s);
    CHECK(strstr(line, "counter 27 MHz, display 250 swaps, 0 shown twice, "
                       "1 dropped, sync 20000 us") != NULL);
}

static void test_longest_fits(void)
{
    bbc_stats_t s = longest();
    char line[BBC_STATS_LINE_MAX];
    size_t n = bbc_stats_line(line, sizeof(line), &s);

    CHECK(n < sizeof(line) - 3u);
    CHECK(n + 1u <= BBC_STATS_LINE_MAX);
    CHECK(n > 150u);
    CHECK(strstr(line, "(throttled)") != NULL);
    CHECK(strstr(line, "wakes 4294967295/4294967295/4294967295, counter 4294967295 MHz") != NULL);
    CHECK(n == strlen(line));
}

static void test_cut_on_field_boundary(void)
{
    bbc_stats_t s = longest();
    char full[BBC_STATS_LINE_MAX];
    char cut[100];
    size_t nfull = bbc_stats_line(full, sizeof(full), &s);
    size_t n = bbc_stats_line(cut, sizeof(cut), &s);

    CHECK(nfull > n);
    CHECK(n < sizeof(cut));
    CHECK(cut[n] == '\0');
    CHECK(strncmp(full, cut, n) == 0);
    CHECK(full[n] == ',');
    CHECK(bbc_stats_line(cut, 1, &s) == 0 && cut[0] == '\0');
    CHECK(bbc_stats_line(cut, 0, &s) == 0);
}

int main(void)
{
    test_typical();
    test_longest_fits();
    test_cut_on_field_boundary();
    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("stats line tests passed\n");
    return 0;
}
