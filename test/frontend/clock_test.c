/* Unit tests for the calendar arithmetic and time zone offsets. */
#include "bbc_clock.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static int civil_is(uint64_t t, unsigned y, unsigned mo, unsigned d, unsigned h, unsigned mi, unsigned s)
{
    unsigned f[6];
    bbc_clock_unix_to_civil(t, f);
    return f[0] == y && f[1] == mo && f[2] == d && f[3] == h && f[4] == mi && f[5] == s;
}

static uint64_t unix_of(unsigned y, unsigned mo, unsigned d, unsigned h, unsigned mi, unsigned s)
{
    unsigned f[6] = {y, mo, d, h, mi, s};
    uint64_t t = 0;
    if (bbc_clock_civil_to_unix(f, &t) != 0)
        return ~0ull;
    return t;
}

static void test_known(void)
{
    CHECK(unix_of(2000, 1, 1, 0, 0, 0) == 946684800ull);
    CHECK(unix_of(2024, 2, 29, 12, 0, 0) == 1709208000ull);
    CHECK(unix_of(2038, 1, 19, 3, 14, 8) == 2147483648ull);
    CHECK(unix_of(2099, 12, 31, 23, 59, 59) == 4102444799ull);
    CHECK(civil_is(946684800ull, 2000, 1, 1, 0, 0, 0));
    CHECK(civil_is(951782400ull, 2000, 2, 29, 0, 0, 0)); /* 2000 is a leap year */
    CHECK(civil_is(951868800ull, 2000, 3, 1, 0, 0, 0));
    CHECK(civil_is(4102444799ull, 2099, 12, 31, 23, 59, 59));
}

static void test_round_trip(void)
{
    /* every day from 2000 to 2099, at an odd time of day */
    uint64_t t = unix_of(2000, 1, 1, 0, 0, 0);
    int bad = 0;
    for (; t < unix_of(2099, 12, 31, 0, 0, 0); t += 86400)
    {
        unsigned f[6];
        uint64_t back = 0;
        bbc_clock_unix_to_civil(t + 12345, f);
        if (bbc_clock_civil_to_unix(f, &back) != 0 || back != t + 12345)
            bad++;
    }
    CHECK(bad == 0);
}

static void test_rejects(void)
{
    uint64_t t;
    unsigned a[6] = {2023, 2, 29, 0, 0, 0}; /* not a leap year */
    unsigned b[6] = {1999, 12, 31, 23, 59, 59};
    unsigned c[6] = {2100, 1, 1, 0, 0, 0};
    unsigned d[6] = {2024, 13, 1, 0, 0, 0};
    unsigned e[6] = {2024, 4, 31, 0, 0, 0};
    unsigned f[6] = {2024, 4, 30, 24, 0, 0};
    unsigned g[6] = {2024, 0, 1, 0, 0, 0};
    CHECK(bbc_clock_civil_to_unix(a, &t) == -1);
    CHECK(bbc_clock_civil_to_unix(b, &t) == -1);
    CHECK(bbc_clock_civil_to_unix(c, &t) == -1);
    CHECK(bbc_clock_civil_to_unix(d, &t) == -1);
    CHECK(bbc_clock_civil_to_unix(e, &t) == -1);
    CHECK(bbc_clock_civil_to_unix(f, &t) == -1);
    CHECK(bbc_clock_civil_to_unix(g, &t) == -1);
}

static void test_fixed_offset(void)
{
    bbc_clock_tz_t tz = {330, 0}; /* +05:30 */
    uint64_t utc = unix_of(2024, 12, 31, 20, 0, 0);
    CHECK(bbc_clock_offset_minutes(&tz, utc) == 330);
    CHECK(civil_is(bbc_clock_local(utc, &tz), 2025, 1, 1, 1, 30, 0)); /* rolls into the next year */
    tz.minutes = -300;
    utc = unix_of(2024, 3, 1, 3, 0, 0);
    CHECK(civil_is(bbc_clock_local(utc, &tz), 2024, 2, 29, 22, 0, 0)); /* back over a leap day */
    tz.minutes = 0;
    CHECK(bbc_clock_local(utc, &tz) == utc);
    /* never wraps below zero */
    tz.minutes = -720;
    CHECK(bbc_clock_local(100, &tz) == 0);
}

/* Last Sunday of March and October for 2020..2035 (days of the month). */
static const struct { unsigned year, march, october; } uk[] = {
    {2020, 29, 25}, {2021, 28, 31}, {2022, 27, 30}, {2023, 26, 29}, {2024, 31, 27}, {2025, 30, 26},
    {2026, 29, 25}, {2027, 28, 31}, {2028, 26, 29}, {2029, 25, 28}, {2030, 31, 27}, {2031, 30, 26},
    {2032, 28, 31}, {2033, 27, 30}, {2034, 26, 29}, {2035, 25, 28},
};

static void test_uk_rule(void)
{
    bbc_clock_tz_t tz = {0, 1};
    for (unsigned i = 0; i < sizeof uk / sizeof uk[0]; i++)
    {
        unsigned y = uk[i].year;
        CHECK(bbc_clock_offset_minutes(&tz, unix_of(y, 1, 15, 12, 0, 0)) == 0);
        CHECK(bbc_clock_offset_minutes(&tz, unix_of(y, 7, 1, 12, 0, 0)) == 60);
        CHECK(bbc_clock_offset_minutes(&tz, unix_of(y, 12, 25, 12, 0, 0)) == 0);
        /* the switch is at 01:00 UTC */
        CHECK(bbc_clock_offset_minutes(&tz, unix_of(y, 3, uk[i].march, 0, 59, 59)) == 0);
        CHECK(bbc_clock_offset_minutes(&tz, unix_of(y, 3, uk[i].march, 1, 0, 0)) == 60);
        CHECK(bbc_clock_offset_minutes(&tz, unix_of(y, 10, uk[i].october, 0, 59, 59)) == 60);
        CHECK(bbc_clock_offset_minutes(&tz, unix_of(y, 10, uk[i].october, 1, 0, 0)) == 0);
        /* the day before the March switch is still GMT */
        CHECK(bbc_clock_offset_minutes(&tz, unix_of(y, 3, uk[i].march - 1, 12, 0, 0)) == 0);
    }
    CHECK(civil_is(bbc_clock_local(unix_of(2024, 7, 1, 12, 0, 0), &tz), 2024, 7, 1, 13, 0, 0));
    CHECK(civil_is(bbc_clock_local(unix_of(2024, 12, 1, 12, 0, 0), &tz), 2024, 12, 1, 12, 0, 0));
}

static void test_utc(void)
{
    bbc_clock_tz_t uk = {0, 1}, fixed = {-300, 0};
    uint64_t utc = unix_of(2024, 7, 1, 12, 0, 0);

    CHECK(bbc_clock_utc(bbc_clock_local(utc, &uk), &uk) == utc);
    CHECK(bbc_clock_utc(bbc_clock_local(utc, &fixed), &fixed) == utc);
    CHECK(bbc_clock_utc(unix_of(2024, 7, 1, 13, 0, 0), &uk) == utc);
    /* round trip across the spring change, on both sides of it */
    for (uint64_t t = unix_of(2024, 3, 30, 0, 0, 0); t < unix_of(2024, 4, 2, 0, 0, 0); t += 900)
    {
        uint64_t l = bbc_clock_local(t, &uk);
        int skipped = l >= unix_of(2024, 3, 31, 1, 0, 0) && l < unix_of(2024, 3, 31, 2, 0, 0);
        CHECK(skipped || bbc_clock_utc(l, &uk) == t);
    }
    /* the hour that repeats in October: the later reading wins */
    uint64_t l = unix_of(2024, 10, 27, 1, 30, 0);
    CHECK(bbc_clock_utc(l, &uk) == unix_of(2024, 10, 27, 1, 30, 0));
    CHECK(bbc_clock_utc(100, &fixed) == 18100);
}

static void test_note_network(void)
{
    bbc_clock_state_t c = {0, 0};

    CHECK(bbc_clock_note_network(&c) == 1 && bbc_clock_source(&c) == BBC_CLOCK_NETWORK);
    CHECK(bbc_clock_note_network(&c) == 0);
    bbc_clock_note(&c, BBC_CLOCK_HAND);
    CHECK(bbc_clock_note_network(&c) == -1 && bbc_clock_source(&c) == BBC_CLOCK_HAND);
}

int main(void)
{
    test_note_network();
    test_known();
    test_round_trip();
    test_rejects();
    test_fixed_offset();
    test_uk_rule();
    test_utc();
    if (failures)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("clock: all tests passed\n");
    return 0;
}
