/* Unit tests for the overrun guard. */
#include "bbc_guard.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static void test_window(void)
{
    bbc_guard_t g;

    bbc_guard_init(&g);
    /* On-time windows and a lone stall never trigger. */
    for (unsigned i = 0; i < 100; i++) {
        CHECK(!bbc_guard_window(&g, i % 7 == 0 ? 1u : 0u, 0u));
    }
    /* Two bad windows in a row trigger; one does not. */
    CHECK(!bbc_guard_window(&g, 28u, 0u));
    CHECK(bbc_guard_window(&g, 28u, 0u));
    /* A bad window between good ones does not add up. */
    bbc_guard_init(&g);
    CHECK(!bbc_guard_window(&g, 5u, 0u));
    CHECK(!bbc_guard_window(&g, 0u, 0u));
    CHECK(!bbc_guard_window(&g, 5u, 0u));
    CHECK(!bbc_guard_window(&g, 2u, 0u));
    CHECK(!bbc_guard_window(&g, 5u, 0u));
    /* An unjudged window between two bad ones breaks the run. */
    bbc_guard_init(&g);
    CHECK(!bbc_guard_window(&g, 5u, 0u));
    bbc_guard_skip(&g);
    CHECK(!bbc_guard_window(&g, 5u, 0u));
}

static void test_slow(void)
{
    bbc_guard_t g;

    /* Slow fields with no resync trigger on the second window. */
    bbc_guard_init(&g);
    CHECK(!bbc_guard_window(&g, 0u, 23500u));
    CHECK(bbc_guard_window(&g, 0u, 23500u));
    /* The field itself, 20000 us, is not slow. */
    bbc_guard_init(&g);
    for (unsigned i = 0; i < 10; i++) {
        CHECK(!bbc_guard_window(&g, 0u, BBC_GUARD_SLOW_US));
    }
    /* A fast window between slow ones resets the run. */
    CHECK(!bbc_guard_window(&g, 0u, 25000u));
    CHECK(!bbc_guard_window(&g, 0u, 19000u));
    CHECK(!bbc_guard_window(&g, 0u, 25000u));
    /* A skipped window does too. */
    bbc_guard_skip(&g);
    CHECK(!bbc_guard_window(&g, 0u, 25000u));
    /* One bad and one slow window do not add together. */
    bbc_guard_init(&g);
    CHECK(!bbc_guard_window(&g, 5u, 1000u));
    CHECK(!bbc_guard_window(&g, 0u, 25000u));
    CHECK(!bbc_guard_window(&g, 5u, 1000u));
    CHECK(!bbc_guard_window(&g, 0u, 25000u));
    /* The settle windows ignore slow input, and the new rate is then judged
     * afresh. */
    bbc_guard_init(&g);
    CHECK(!bbc_guard_window(&g, 0u, 32000u));
    CHECK(bbc_guard_window(&g, 0u, 32000u));
    for (unsigned i = 0; i < BBC_GUARD_SETTLE_WINDOWS; i++) {
        CHECK(!bbc_guard_window(&g, 0u, 32000u));
    }
    CHECK(!bbc_guard_window(&g, 0u, 32000u));
    CHECK(bbc_guard_window(&g, 0u, 32000u));
}

static void test_settle(void)
{
    bbc_guard_t g;

    bbc_guard_init(&g);
    CHECK(!bbc_guard_window(&g, 30u, 0u));
    CHECK(bbc_guard_window(&g, 30u, 0u));
    /* The windows after a step belong to the old rate and are ignored. */
    for (unsigned i = 0; i < BBC_GUARD_SETTLE_WINDOWS; i++) {
        CHECK(!bbc_guard_window(&g, 30u, 0u));
    }
    /* Then the new rate is judged afresh. */
    CHECK(!bbc_guard_window(&g, 30u, 0u));
    CHECK(bbc_guard_window(&g, 30u, 0u));
}

static void test_step(void)
{
    CHECK(bbc_guard_step(BBC_OVERCLOCK_8X, 8u) == BBC_OVERCLOCK_4X);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_4X, 4u) == BBC_OVERCLOCK_2X);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_2X, 2u) == BBC_OVERCLOCK_OFF);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_OFF, 1u) == BBC_OVERCLOCK_OFF);
    /* Max steps from the ratio the governor reached. */
    CHECK(bbc_guard_step(BBC_OVERCLOCK_64X, 64u) == BBC_OVERCLOCK_32X);
    /* "max" at a ratio between two steps drops to the step below it. */
    CHECK(bbc_guard_step(BBC_OVERCLOCK_MAX, 12u) == BBC_OVERCLOCK_4X);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_MAX, 3u) == BBC_OVERCLOCK_OFF);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_32X, 32u) == BBC_OVERCLOCK_16X);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_16X, 16u) == BBC_OVERCLOCK_8X);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_MAX, 64u) == BBC_OVERCLOCK_32X);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_MAX, 8u) == BBC_OVERCLOCK_4X);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_MAX, 4u) == BBC_OVERCLOCK_2X);
    CHECK(bbc_guard_step(BBC_OVERCLOCK_MAX, 2u) == BBC_OVERCLOCK_OFF);
}

static void test_judge(void)
{
    bbc_guard_t g;

    /* The call site's sequence: a first bad window must not clear itself. */
    bbc_guard_init(&g);
    CHECK(!bbc_guard_judge(&g, 1, 0u, 25000u));
    CHECK(bbc_guard_judge(&g, 1, 0u, 25000u));
    bbc_guard_init(&g);
    CHECK(!bbc_guard_judge(&g, 1, 30u, 0u));
    CHECK(bbc_guard_judge(&g, 1, 30u, 0u));
    /* A judged window under the limits ends the run. */
    bbc_guard_init(&g);
    CHECK(!bbc_guard_judge(&g, 1, 0u, 25000u));
    CHECK(!bbc_guard_judge(&g, 1, 0u, 15000u));
    CHECK(!bbc_guard_judge(&g, 1, 0u, 25000u));
    /* An unjudged window (menu, fast-forward) breaks the run and never fires. */
    bbc_guard_init(&g);
    CHECK(!bbc_guard_judge(&g, 1, 0u, 25000u));
    CHECK(!bbc_guard_judge(&g, 0, 30u, 90000u));
    CHECK(!bbc_guard_judge(&g, 1, 0u, 25000u));
    CHECK(bbc_guard_judge(&g, 1, 0u, 25000u));
}

int main(void)
{
    test_window();
    test_judge();
    test_slow();
    test_settle();
    test_step();
    if (failures == 0) {
        printf("guard tests passed\n");
        return 0;
    }
    return 1;
}
