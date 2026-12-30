/* Unit tests for the control connection log folding. */
#include "ctl_chatter.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static void test_churn_is_one_line(void)
{
    ctl_chatter_t t;
    uint32_t addr, n;
    unsigned lines = 0;

    ctl_chatter_init(&t);
    for (uint32_t i = 0; i < 50u; i++) {
        lines += (unsigned)ctl_chatter_in(&t, 0x0A000001u, i * 200u);
        ctl_chatter_out(&t, 0x0A000001u, i * 200u + 20u);
        CHECK(!ctl_chatter_poll(&t, i * 200u + 30u, &addr, &n));
    }
    CHECK(lines == 1u);
    CHECK(!ctl_chatter_poll(&t, 9999u + 9000u, &addr, &n));
    CHECK(ctl_chatter_poll(&t, 9800u + 20u + CTL_CHATTER_QUIET_MS, &addr, &n));
    CHECK(addr == 0x0A000001u && n == 50u);
    CHECK(!ctl_chatter_poll(&t, 100000u, &addr, &n));
}

static void test_open_client_is_not_reported(void)
{
    ctl_chatter_t t;
    uint32_t addr, n;

    ctl_chatter_init(&t);
    CHECK(ctl_chatter_in(&t, 7u, 0));
    CHECK(!ctl_chatter_poll(&t, 1000000u, &addr, &n));
    ctl_chatter_out(&t, 7u, 1000000u);
    CHECK(!ctl_chatter_poll(&t, 1000000u + 9999u, &addr, &n));
    CHECK(ctl_chatter_poll(&t, 1000000u + CTL_CHATTER_QUIET_MS, &addr, &n));
    CHECK(addr == 7u && n == 1u);
    /* Back again after the report: a new arrival. */
    CHECK(ctl_chatter_in(&t, 7u, 2000000u));
}

static void test_two_addresses(void)
{
    ctl_chatter_t t;

    ctl_chatter_init(&t);
    CHECK(ctl_chatter_in(&t, 1u, 0));
    CHECK(ctl_chatter_in(&t, 2u, 10u));
    CHECK(!ctl_chatter_in(&t, 1u, 20u));
}

static void test_slot_reuse_reports_summary(void)
{
    ctl_chatter_t t;
    uint32_t addr, n;

    ctl_chatter_init(&t);
    for (uint32_t a = 1; a <= CTL_CHATTER_TABLE; a++) {
        ctl_chatter_in(&t, a, a * 10u);
        ctl_chatter_out(&t, a, a * 10u);
    }
    ctl_chatter_in(&t, 1u, 100u);
    ctl_chatter_out(&t, 1u, 100u);
    /* Address 2 has been idle longest; a ninth address takes its slot. */
    CHECK(ctl_chatter_in(&t, 99u, 200u));
    CHECK(!ctl_chatter_poll(&t, 200u, &addr, &n));
    /* Address 1 had two sessions; reuse of its slot reports it. */
    for (uint32_t a = 100; a < 100u + CTL_CHATTER_TABLE; a++) {
        ctl_chatter_in(&t, a, 300u);
        ctl_chatter_out(&t, a, 300u);
    }
    CHECK(ctl_chatter_poll(&t, 300u, &addr, &n));
    CHECK(n >= 1u);
}

int main(void)
{
    test_churn_is_one_line();
    test_open_client_is_not_reported();
    test_two_addresses();
    test_slot_reuse_reports_summary();
    if (failures == 0) {
        printf("ctl_chatter: all tests passed\n");
    }
    return failures != 0;
}
