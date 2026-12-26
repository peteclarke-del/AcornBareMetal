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
    return s;
}

static void test_typical(void)
{
    bbc_stats_t s = {250, 5000, 5530, 0, 0, 0, 4, 1500, 74, 0, 70, {50, 50, 50}};
    char line[256];
    size_t n = bbc_stats_line(line, sizeof(line), &s);

    CHECK(n == strlen(line));
    CHECK(strcmp(line, "live: 250 fields in 5000 ms, busiest 5.53 ms, started up to 0.00 ms late, "
                       "0 resyncs, 0 audio underruns, Pi 4, ARM 1500 MHz, 74 C, idle 70%, "
                       "cores idle 50/50/50%") == 0);
}

static void test_longest_fits(void)
{
    bbc_stats_t s = longest();
    char line[256];
    size_t n = bbc_stats_line(line, sizeof(line), &s);

    CHECK(n < sizeof(line) - 3u);
    CHECK(n > 150u);
    CHECK(strstr(line, "(throttled)") != NULL);
    CHECK(strcmp(line + n - 22, "cores idle 100/100/100%") == 0 ||
          strcmp(line + n - 23, "cores idle 100/100/100%") == 0);
}

static void test_cut_on_field_boundary(void)
{
    bbc_stats_t s = longest();
    char full[256];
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
