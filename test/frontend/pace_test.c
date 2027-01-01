/* The pacer against a model display clock: exact and drifting 50 Hz, a late
 * field, 60 Hz and other rates, unlock and relock, jitter. */

#include "bbc_pace.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static int failures;

#define CHECK(c, ...)                                                          \
    do {                                                                       \
        if (!(c)) {                                                            \
            printf("FAIL line %d: ", __LINE__);                                \
            printf(__VA_ARGS__);                                               \
            printf("\n");                                                      \
            failures++;                                                        \
        }                                                                      \
    } while (0)

typedef struct
{
    unsigned runs;
    unsigned repeats;
    unsigned max_gap; /* most syncs between two runs */
} result_t;

/* Syncs arrive every period_us (scaled by ppm) with optional jitter. */
static result_t drive(bbc_pace_t *p, unsigned syncs, double period_us,
                      unsigned jitter, uint64_t *clock)
{
    result_t r = {0, 0, 0};
    unsigned gap = 0;

    for (unsigned i = 0; i < syncs; i++) {
        *clock += (uint64_t)period_us;
        uint64_t t = *clock;

        if (jitter != 0) {
            t += (unsigned)(rand() % (2 * jitter + 1)) - jitter;
        }
        bbc_pace_sync(p, t);
        gap++;
        if (bbc_pace_decide(p) == BBC_PACE_RUN) {
            r.runs++;
            if (gap > r.max_gap) {
                r.max_gap = gap;
            }
            gap = 0;
        } else {
            r.repeats++;
        }
    }
    return r;
}

static void test_exact(void)
{
    bbc_pace_t p;
    uint64_t clk = 1000;
    result_t r;

    bbc_pace_init(&p);
    CHECK(!bbc_pace_locked(&p), "locked before any sync");
    r = drive(&p, 17, 20000, 0, &clk);
    CHECK(bbc_pace_locked(&p), "not locked after 17 syncs at 50 Hz");
    r = drive(&p, 1000, 20000, 0, &clk);
    CHECK(r.runs == 1000 && r.repeats == 0, "exact: %u runs %u repeats",
          r.runs, r.repeats);
}

static void test_drift(void)
{
    double ppm[2] = {1.0005, 0.9995};

    for (int i = 0; i < 2; i++) {
        bbc_pace_t p;
        uint64_t clk = 0;
        result_t r;

        bbc_pace_init(&p);
        drive(&p, 20, 20000.0 * ppm[i], 0, &clk);
        r = drive(&p, 5000, 20000.0 * ppm[i], 0, &clk);
        CHECK(bbc_pace_locked(&p), "drift %d unlocked", i);
        CHECK(r.repeats == 0 && r.runs == 5000, "drift %d: %u repeats", i,
              r.repeats);
    }
}

static void test_jitter(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;
    result_t r;

    srand(7);
    bbc_pace_init(&p);
    drive(&p, 30, 20000, 200, &clk);
    r = drive(&p, 3000, 20000, 200, &clk);
    CHECK(bbc_pace_locked(&p), "jitter: unlocked");
    CHECK(r.repeats == 0, "jitter: %u repeats", r.repeats);
}

/* Most syncs are timed; one in BBC_PACE_RESYNC_SYNCS is waited for, and only
 * with the lead the wait needs. */
static void test_coast(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;
    uint64_t sync;
    unsigned i;

    bbc_pace_init(&p);
    drive(&p, 30, 20000, 0, &clk);
    sync = bbc_pace_next_sync(&p);
    CHECK(sync == p.last_sync_us + 20000u, "next sync %llu",
          (unsigned long long)sync);
    CHECK(!bbc_pace_wait_due(&p, p.last_sync_us + 9000u), "wait due at once");
    CHECK(bbc_pace_wake_at(&p, p.last_sync_us + 9000u) == sync,
          "timed sync wakes early");
    for (i = 0; i + 1u < BBC_PACE_RESYNC_SYNCS; i++) {
        bbc_pace_coast(&p);
    }
    sync = bbc_pace_next_sync(&p);
    CHECK(sync == clk + 20000u * BBC_PACE_RESYNC_SYNCS, "coast drifted");
    CHECK(bbc_pace_wait_due(&p, sync - 9000u), "wait not due");
    CHECK(bbc_pace_wake_at(&p, sync - 9000u) == sync - BBC_PACE_WAIT_LEAD_US,
          "waited sync wakes at %llu",
          (unsigned long long)bbc_pace_wake_at(&p, sync - 9000u));
    CHECK(!bbc_pace_wait_due(&p, sync - BBC_PACE_WAIT_MIN_US + 1u),
          "wait entered without its lead");
    CHECK(bbc_pace_wake_at(&p, sync - 1000u) == sync, "late field wakes early");
    CHECK(bbc_pace_sync(&p, sync) == 20000u && p.coasted == 0u,
          "a waited sync did not end the coast");
}

/* One sync in BBC_PACE_RESYNC_SYNCS waited for at the display's real time,
 * the rest timed; a field that overruns is caught up as the loop does. */
static void coast_run(bbc_pace_t *p, unsigned waits, double real_us,
                      uint64_t *clock)
{
    for (unsigned w = 0; w < waits; w++) {
        for (unsigned i = 0; i + 1u < BBC_PACE_RESYNC_SYNCS; i++) {
            bbc_pace_coast(p);
        }
        *clock += (uint64_t)(real_us * BBC_PACE_RESYNC_SYNCS);
        bbc_pace_sync(p, *clock);
    }
}

/* The period follows the display while most syncs are timed: a display a
 * little off the first measurement is tracked, not left to drift. */
static void test_coast_tracks(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;

    bbc_pace_init(&p);
    drive(&p, 24, 20000, 0, &clk);
    coast_run(&p, 60, 20060.0, &clk);
    /* The eighth-step average rounds down, so it settles a few under. */
    CHECK(p.period_us >= 20050u && p.period_us <= 20062u,
          "coasting period %u", p.period_us);
    CHECK(bbc_pace_locked(&p), "coasting lost the lock");
    CHECK(p.ignored == 0, "coasting ignored %u", p.ignored);
}

/* A sync taken after the loop stood still, at no whole count of the syncs
 * timed, leaves the period alone. */
static void test_stall(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;

    bbc_pace_init(&p);
    drive(&p, 24, 20000, 0, &clk);
    for (unsigned i = 0; i < 5u; i++) {
        bbc_pace_coast(&p);
    }
    clk += 20000u * 9u;
    CHECK(bbc_pace_sync(&p, clk) == 20000u, "stall moved the period");
    clk += 20000u * 3u;
    CHECK(bbc_pace_sync(&p, clk) == 20000u, "late swap moved the period");
    CHECK(p.ignored == 2 && bbc_pace_locked(&p), "stall: ignored %u",
          p.ignored);
    coast_run(&p, 4, 20000.0, &clk);
    CHECK(p.period_us == 20000u && p.misfit == 0u, "after stall %u",
          p.period_us);
}

/* A display that changes rate while syncs are timed is measured afresh. */
static void test_coast_rate_change(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;
    unsigned waited = 0;

    bbc_pace_init(&p);
    drive(&p, 24, 20000, 0, &clk);
    coast_run(&p, BBC_PACE_MISFIT_SYNCS, 16667.0, &clk);
    CHECK(!bbc_pace_locked(&p), "locked at the old rate");
    while (bbc_pace_wait_due(&p, clk) && waited < 100u) {
        clk += 16667u;
        bbc_pace_sync(&p, clk);
        waited++;
    }
    CHECK(waited == BBC_PACE_REMEASURE_SYNCS, "waited %u", waited);
    CHECK(p.period_us >= 16660u && p.period_us <= 16674u,
          "new rate period %u", p.period_us);
}

static void test_late(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;
    unsigned period;

    bbc_pace_init(&p);
    drive(&p, 40, 20000, 0, &clk);
    /* A sync arrives after two periods: the interval is not measured and
     * the lock holds. */
    clk += 40000;
    period = bbc_pace_sync(&p, clk);
    CHECK(period == 20000, "late sync moved period to %u", period);
    CHECK(bbc_pace_locked(&p), "late sync broke the lock");
    CHECK(bbc_pace_decide(&p) == BBC_PACE_RUN, "late sync did not run");
    CHECK(p.ignored == 1, "ignored %u", p.ignored);
}

static void test_rate(double hz, unsigned want_gap)
{
    bbc_pace_t p;
    uint64_t clk = 0;
    result_t r;

    bbc_pace_init(&p);
    drive(&p, 40, 1e6 / hz, 0, &clk);
    CHECK(!bbc_pace_locked(&p), "%.2f Hz locked", hz);
    r = drive(&p, 6000, 1e6 / hz, 0, &clk);
    /* Fields per second of display time: 50, or the display rate if lower. */
    double rate = (double)r.runs / (6000.0 / hz);
    double want = hz < 50.0 ? hz : 50.0;

    CHECK(rate > want * 0.98 && rate < want * 1.02,
          "%.2f Hz: %u runs in 6000 (%.2f/s)", hz, r.runs, rate);
    CHECK(r.max_gap <= want_gap, "%.2f Hz: gap %u > %u", hz, r.max_gap,
          want_gap);
}

static void test_60hz_exact(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;
    result_t r;

    bbc_pace_init(&p);
    drive(&p, 40, 16667, 0, &clk);
    r = drive(&p, 600, 16667, 0, &clk);
    CHECK(r.runs >= 498 && r.runs <= 502, "60 Hz: %u runs in 600", r.runs);
    CHECK(r.max_gap == 2, "60 Hz: gap %u", r.max_gap);
}

static void test_relock(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;
    result_t r;

    bbc_pace_init(&p);
    drive(&p, 40, 20000, 0, &clk);
    CHECK(bbc_pace_locked(&p), "relock: first lock");
    drive(&p, 60, 16667, 0, &clk);
    CHECK(!bbc_pace_locked(&p), "relock: still locked at 60 Hz");
    r = drive(&p, 60, 20000, 0, &clk);
    CHECK(bbc_pace_locked(&p), "relock: not locked after return to 50 Hz");
    CHECK(r.runs >= 40, "relock: %u runs", r.runs);
    /* A single outlier at the right interval does not unlock. */
    clk += 9000;
    bbc_pace_sync(&p, clk);
    CHECK(bbc_pace_locked(&p), "short interval unlocked");
}

static void test_start_up(void)
{
    static const double hz[] = {30.0, 120.0, 144.0, 200.0};

    for (unsigned i = 0; i < sizeof hz / sizeof hz[0]; i++) {
        bbc_pace_t p;
        uint64_t clk = 0;
        result_t r;
        double want = hz[i] < 50.0 ? hz[i] : 50.0;

        bbc_pace_init(&p);
        drive(&p, 24, 1e6 / hz[i], 0, &clk);
        CHECK(bbc_pace_usable(&p), "%.0f Hz not usable", hz[i]);
        CHECK(p.period_us > 1e6 / hz[i] - 5 && p.period_us < 1e6 / hz[i] + 5,
              "%.0f Hz: period %u", hz[i], p.period_us);
        r = drive(&p, 6000, 1e6 / hz[i], 0, &clk);
        double rate = (double)r.runs / (6000.0 / hz[i]);

        CHECK(rate > want * 0.98 && rate < want * 1.02,
              "%.0f Hz: %.2f runs/s", hz[i], rate);
    }
}

static void test_usable(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;

    bbc_pace_init(&p);
    CHECK(!bbc_pace_usable(&p), "usable before any sync");
    drive(&p, 24, 1e6 / 500.0, 0, &clk);
    CHECK(!bbc_pace_usable(&p), "500 Hz usable");
    bbc_pace_init(&p);
    clk = 0;
    drive(&p, 24, 1e6 / 10.0, 0, &clk);
    CHECK(!bbc_pace_usable(&p), "10 Hz usable");
}

static void test_fresh_late(void)
{
    bbc_pace_t p;
    uint64_t clk = 0;

    bbc_pace_init(&p);
    drive(&p, 24, 20000, 0, &clk);
    CHECK(bbc_pace_fresh(&p, clk + 5000), "recent sync not fresh");
    CHECK(!bbc_pace_late(&p, clk + 5000), "early field late");
    CHECK(!bbc_pace_late(&p, clk + 19999), "field just in time late");
    CHECK(bbc_pace_late(&p, clk + 20000), "missed sync not late");
    CHECK(bbc_pace_late(&p, clk + 59999), "field two periods on not late");
    CHECK(!bbc_pace_fresh(&p, clk + 60000), "stale sync fresh");
    CHECK(!bbc_pace_late(&p, clk + 60000), "stale sync counts as late");
}

int main(void)
{
    test_start_up();
    test_usable();
    test_fresh_late();
    test_exact();
    test_drift();
    test_jitter();
    test_coast();
    test_coast_tracks();
    test_stall();
    test_coast_rate_change();
    test_late();
    test_60hz_exact();
    test_rate(60.0, 2);
    test_rate(59.94, 2);
    test_rate(75.0, 2);
    test_rate(100.0, 2);
    test_rate(40.0, 1);
    test_relock();
    if (failures != 0) {
        printf("pace: %d failures\n", failures);
        return 1;
    }
    printf("pace: ok\n");
    return 0;
}
