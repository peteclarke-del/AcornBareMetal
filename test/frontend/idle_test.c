/* Unit tests for the idle wait plan and the idle accumulator. */
#include "bbc_idle.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static void test_plan(void)
{
    bbc_idle_plan_t p;

    p = bbc_idle_plan(1000, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_DONE);
    p = bbc_idle_plan(1001, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_DONE);
    p = bbc_idle_plan(900, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_SPIN);
    p = bbc_idle_plan(700, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_SPIN);
    p = bbc_idle_plan(699, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_SLEEP && p.wake_us == 700);
}

static void test_plan_without_timer(void)
{
    bbc_idle_plan_t p;

    /* The next tick is past the spin margin: spin. */
    p = bbc_idle_plan(0, 20000, 300, 0, 25000);
    CHECK(p.action == BBC_IDLE_SPIN);
    /* A tick before the margin ends a sleep. */
    p = bbc_idle_plan(0, 20000, 300, 0, 10000);
    CHECK(p.action == BBC_IDLE_SLEEP && p.wake_us == 10000);
    /* A tick already due is no guarantee. */
    p = bbc_idle_plan(10000, 20000, 300, 0, 10000);
    CHECK(p.action == BBC_IDLE_SPIN);
}

static void test_accumulator(void)
{
    bbc_idle_t idle;

    bbc_idle_reset(&idle);
    CHECK(bbc_idle_percent(&idle, 0) == 0);
    CHECK(bbc_idle_percent(&idle, 1000) == 0);
    bbc_idle_add_sleep(&idle, 100, 400);
    bbc_idle_add_sleep(&idle, 500, 500);
    bbc_idle_add_sleep(&idle, 600, 500);
    CHECK(idle.slept_us == 300);
    CHECK(bbc_idle_percent(&idle, 1000) == 30);
    CHECK(bbc_idle_percent(&idle, 200) == 100);
    bbc_idle_reset(&idle);
    CHECK(idle.slept_us == 0);
}

int main(void)
{
    test_plan();
    test_plan_without_timer();
    test_accumulator();
    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("idle tests passed\n");
    return 0;
}
