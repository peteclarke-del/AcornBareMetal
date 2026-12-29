/* Unit tests for the SNTP packet builder and reply checks. */
#include "bbc_sntp.h"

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

#define MARKER 0x1122334455667788ull

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* A good reply carrying NTP seconds `ntp_s`. */
static void reply(uint8_t p[48], uint32_t ntp_s)
{
    memset(p, 0, 48);
    p[0] = (0 << 6) | (4 << 3) | 4;
    p[1] = 2;
    put32(p + 24, (uint32_t)(MARKER >> 32));
    put32(p + 28, (uint32_t)MARKER);
    put32(p + 40, ntp_s);
    put32(p + 44, 0x80000000u);
}

static void test_query(void)
{
    uint8_t p[48];
    memset(p, 0xff, sizeof p);
    CHECK(bbc_sntp_query(p, MARKER) == 48);
    CHECK(p[0] == 0x23);
    CHECK(p[1] == 0 && p[39] == 0);
    CHECK(p[40] == 0x11 && p[43] == 0x44 && p[44] == 0x55 && p[47] == 0x88);
}

static void test_good(void)
{
    uint8_t p[48];
    uint64_t t = 0;
    /* 2026-03-01 12:00:00 UTC = 1772366400 */
    reply(p, (uint32_t)(1772366400ull + 2208988800ull));
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_OK);
    CHECK(t == 1772366400ull);
    /* a longer packet with extension fields is accepted */
    CHECK(bbc_sntp_parse(p, 68, MARKER, &t) == BBC_SNTP_OK);
    /* broadcast mode */
    p[0] = (4 << 3) | 5;
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_OK);
}

static void test_era(void)
{
    uint8_t p[48];
    uint64_t t = 0;
    /* 2040-01-01 00:00:00 UTC is Unix 2208988800, NTP 4417977600: the seconds
     * field has wrapped to 123010304 (era 1). */
    reply(p, 123010304u);
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_OK);
    CHECK(t == 2208988800ull);
    /* 2035-12-31 23:59:59 UTC is the last second of era 0 that is not wrapped */
    reply(p, (uint32_t)(2082844799ull + 2208988800ull));
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_OK);
    CHECK(t == 2082844799ull);
}

static void test_rejects(void)
{
    uint8_t p[48];
    uint64_t t = 0;
    uint32_t good = (uint32_t)(1772366400ull + 2208988800ull);

    reply(p, good);
    CHECK(bbc_sntp_parse(p, 47, MARKER, &t) == BBC_SNTP_SHORT);
    CHECK(bbc_sntp_parse(p, 0, MARKER, &t) == BBC_SNTP_SHORT);

    reply(p, good);
    p[0] = (4 << 3) | 3; /* our own query echoed */
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_BAD_MODE);

    reply(p, good);
    p[0] = (2 << 3) | 4;
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_BAD_VERSION);
    p[0] = (3 << 3) | 4;
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_OK);

    reply(p, good);
    p[0] |= 3 << 6;
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_ALARM);

    reply(p, good);
    p[1] = 0;
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_KISS);
    p[1] = 16;
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_KISS);
    p[1] = 15;
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_OK);

    reply(p, good);
    CHECK(bbc_sntp_parse(p, 48, MARKER + 1, &t) == BBC_SNTP_NO_MATCH);
    CHECK(bbc_sntp_parse(p, 48, MARKER ^ (1ull << 32), &t) == BBC_SNTP_NO_MATCH);

    /* A refusal that does not answer this query is ignored, not final. */
    reply(p, good);
    p[1] = 0;
    CHECK(bbc_sntp_parse(p, 48, MARKER + 1, &t) == BBC_SNTP_NO_MATCH);
    p[1] = 2;
    p[0] |= 3 << 6;
    CHECK(bbc_sntp_parse(p, 48, MARKER + 1, &t) == BBC_SNTP_NO_MATCH);
    p[0] = (4 << 3) | 3;
    CHECK(bbc_sntp_parse(p, 48, MARKER + 1, &t) == BBC_SNTP_NO_MATCH);

    reply(p, 0);
    put32(p + 44, 0);
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_NO_TIME);

    /* 2025-12-31 23:59:59 UTC */
    reply(p, (uint32_t)(1767225599ull + 2208988800ull));
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_OUT_OF_RANGE);
    /* 1970 */
    reply(p, (uint32_t)2208988800ull);
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_OUT_OF_RANGE);
    /* 2026-01-01 00:00:00 is the first accepted second */
    reply(p, (uint32_t)(1767225600ull + 2208988800ull));
    CHECK(bbc_sntp_parse(p, 48, MARKER, &t) == BBC_SNTP_OK && t == 1767225600ull);
}

static void test_text(void)
{
    for (int r = BBC_SNTP_OK; r <= BBC_SNTP_OUT_OF_RANGE; r++)
        CHECK(strcmp(bbc_sntp_result_text((bbc_sntp_result_t)r), "unknown") != 0);
}

static void test_task_action(void)
{
    /* enabled, net_ready, task_alive, hand_clock */
    CHECK(bbc_sntp_task_action(1, 1, 0, 0) == BBC_SNTP_TASK_START);
    CHECK(bbc_sntp_task_action(0, 1, 0, 0) == BBC_SNTP_TASK_NONE);
    CHECK(bbc_sntp_task_action(1, 0, 0, 0) == BBC_SNTP_TASK_NONE);
    CHECK(bbc_sntp_task_action(1, 1, 1, 0) == BBC_SNTP_TASK_NONE);
    CHECK(bbc_sntp_task_action(1, 1, 0, 1) == BBC_SNTP_TASK_NONE);
    /* off, then on again after the task has ended */
    CHECK(bbc_sntp_task_action(0, 1, 1, 0) == BBC_SNTP_TASK_NONE);
    CHECK(bbc_sntp_task_action(1, 1, 0, 0) == BBC_SNTP_TASK_START);
}

static void test_gate(void)
{
    bbc_sntp_gate_t g = {0};

    /* enabled, net_ready, hand_clock */
    CHECK(bbc_sntp_gate_try_start(&g, 1, 0, 0) == 0); /* no network yet */
    CHECK(bbc_sntp_gate_try_start(&g, 1, 1, 0) == 1);
    CHECK(bbc_sntp_gate_try_start(&g, 1, 1, 0) == 0); /* one task at a time */
    /* switched off: the task returns; switched on again: a new one starts */
    CHECK(bbc_sntp_gate_try_start(&g, 0, 1, 0) == 0);
    bbc_sntp_gate_finished(&g);
    CHECK(bbc_sntp_gate_try_start(&g, 0, 1, 0) == 0);
    CHECK(bbc_sntp_gate_try_start(&g, 1, 1, 0) == 1);
    /* a clock set by hand ends the task for good */
    bbc_sntp_gate_finished(&g);
    CHECK(bbc_sntp_gate_try_start(&g, 1, 1, 1) == 0);
}

int main(void)
{
    test_query();
    test_good();
    test_era();
    test_rejects();
    test_text();
    test_task_action();
    test_gate();
    if (failures)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("sntp: all tests passed\n");
    return 0;
}
