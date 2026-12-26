/* Unit tests for the ARM clock choice. */
#include "bbc_eco.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

#define BUDGET 20000u

static unsigned next(bbc_eco_t *e, unsigned mhz, unsigned busy)
{
    return bbc_eco_next(e, mhz, busy, BUDGET, 600, 1500, 100);
}

static void test_raise_at_once(void)
{
    bbc_eco_t e;

    bbc_eco_init(&e);
    /* 14 ms of 20 at 600 MHz is 70%: held. 15 ms is over: 1500 MHz needs
     * 15 * 600 / 1500 = 6 ms, 30%; the lowest step within 60% is 800. */
    CHECK(next(&e, 600, 14000) == 600);
    CHECK(next(&e, 600, 15000) == 800);
    /* Between the target (60%) and the raise level (70%) the clock stays. */
    CHECK(next(&e, 600, 13000) == 600);
    CHECK(next(&e, 1000, 13000) == 1000);
    /* Far over budget goes to the top. */
    CHECK(next(&e, 600, 40000) == 1500);
}

static void test_lower_after_hold(void)
{
    bbc_eco_t e;

    bbc_eco_init(&e);
    /* 3 ms at 1500 MHz: 4.5 cycle-ms; 600 MHz would take 7.5 ms, 37%. */
    CHECK(next(&e, 1500, 3000) == 1500);
    CHECK(next(&e, 1500, 3000) == 1500);
    CHECK(next(&e, 1500, 3000) == 600);
    /* A window that does not allow a lower step restarts the count. */
    bbc_eco_init(&e);
    CHECK(next(&e, 1500, 3000) == 1500);
    CHECK(next(&e, 1500, 3000) == 1500);
    CHECK(next(&e, 1500, 12000) == 1500);
    CHECK(next(&e, 1500, 3000) == 1500);
    CHECK(next(&e, 1500, 3000) == 1500);
    CHECK(next(&e, 1500, 3000) == 600);
}

static void test_steps_and_limits(void)
{
    bbc_eco_t e;

    bbc_eco_init(&e);
    /* 6 ms at 1500 MHz is 9 cycle-ms: 60% of 20 ms needs 750 MHz, rounded up
     * to the 800 MHz step. */
    for (int i = 0; i < 2; i++) {
        CHECK(next(&e, 1500, 6000) == 1500);
    }
    CHECK(next(&e, 1500, 6000) == 800);
    /* Never below the minimum or above the maximum. */
    bbc_eco_init(&e);
    CHECK(bbc_eco_next(&e, 1500, 1, BUDGET, 600, 1500, 100) == 1500);
    CHECK(bbc_eco_next(&e, 1500, 1, BUDGET, 600, 1500, 100) == 1500);
    CHECK(bbc_eco_next(&e, 1500, 1, BUDGET, 600, 1500, 100) == 600);
    CHECK(bbc_eco_next(&e, 600, 19000, BUDGET, 600, 1000, 100) == 1000);
    /* A clock outside the range is pulled in. */
    CHECK(bbc_eco_next(&e, 2000, 19000, BUDGET, 600, 1500, 100) == 1500);
}

static void test_no_reading(void)
{
    bbc_eco_t e;

    bbc_eco_init(&e);
    CHECK(next(&e, 900, 0) == 900);
    CHECK(bbc_eco_next(&e, 900, 5000, 0, 600, 1500, 100) == 900);
    CHECK(bbc_eco_next(&e, 900, 5000, BUDGET, 600, 1500, 0) == 900);
    CHECK(bbc_eco_next(&e, 0, 5000, BUDGET, 600, 1500, 100) == 0);
    CHECK(bbc_eco_next(&e, 900, 5000, BUDGET, 1500, 600, 100) == 900);
}

static void test_field_over(void)
{
    CHECK(!bbc_eco_field_over(14000, BUDGET));
    CHECK(bbc_eco_field_over(14001, BUDGET));
    CHECK(bbc_eco_field_over(40000, BUDGET));
}

static void test_load_includes_workers(void)
{
    unsigned idle[3] = {99, 99, 99};

    CHECK(bbc_eco_load_us(6000, BUDGET, idle, 3, 0) == 6000);
    /* A worker 70% busy needs 14 ms of the field whatever core 0 does. */
    idle[1] = 30;
    CHECK(bbc_eco_load_us(6000, BUDGET, idle, 3, 0) == 14000);
    CHECK(bbc_eco_load_us(15000, BUDGET, idle, 3, 0) == 15000);
    /* Behind counts as full; idle above 100 is clamped. */
    idle[1] = 200;
    CHECK(bbc_eco_load_us(6000, BUDGET, idle, 3, 1) == BUDGET);
    CHECK(bbc_eco_load_us(6000, BUDGET, idle, 3, 0) == 6000);
    CHECK(bbc_eco_load_us(6000, BUDGET, idle, 0, 0) == 6000);
}

int main(void)
{
    test_field_over();
    test_load_includes_workers();
    test_raise_at_once();
    test_lower_after_hold();
    test_steps_and_limits();
    test_no_reading();
    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("eco tests passed\n");
    return 0;
}
