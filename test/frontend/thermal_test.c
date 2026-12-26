/* Unit tests for the throttle state and its once-per-episode notice. */
#include "bbc_thermal.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static void test_episode(void)
{
    bbc_thermal_t t;
    bbc_thermal_reading_t r;

    bbc_thermal_init(&t);
    r = bbc_thermal_update(&t, 1500, 1500);
    CHECK(!r.throttled && !r.notice);
    r = bbc_thermal_update(&t, 600, 1500);
    CHECK(r.throttled && r.notice);
    r = bbc_thermal_update(&t, 600, 1500);
    CHECK(r.throttled && !r.notice);
    r = bbc_thermal_update(&t, 1000, 1500);
    CHECK(r.throttled && !r.notice);
    r = bbc_thermal_update(&t, 1500, 1500);
    CHECK(!r.throttled && !r.notice);
    r = bbc_thermal_update(&t, 600, 1500);
    CHECK(r.throttled && r.notice);
}

static void test_unknown(void)
{
    bbc_thermal_t t;
    bbc_thermal_reading_t r;

    bbc_thermal_init(&t);
    r = bbc_thermal_update(&t, 0, 1500);
    CHECK(!r.throttled && !r.notice);
    r = bbc_thermal_update(&t, 600, 0);
    CHECK(!r.throttled && !r.notice);
    r = bbc_thermal_update(&t, 600, 1500);
    CHECK(r.throttled && r.notice);
    /* A failed read keeps the state and gives no second notice. */
    r = bbc_thermal_update(&t, 0, 1500);
    CHECK(r.throttled && !r.notice);
    /* A clock above the stated maximum is not throttled. */
    r = bbc_thermal_update(&t, 1800, 1500);
    CHECK(!r.throttled);
}

static void test_is_throttled(void)
{
    CHECK(bbc_thermal_is_throttled(600, 1500));
    CHECK(!bbc_thermal_is_throttled(1500, 1500));
    CHECK(!bbc_thermal_is_throttled(0, 1500));
    CHECK(!bbc_thermal_is_throttled(600, 0));
}

int main(void)
{
    test_episode();
    test_unknown();
    test_is_throttled();
    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("thermal tests passed\n");
    return 0;
}
