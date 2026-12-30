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

static void test_power_flags(void)
{
    bbc_thermal_t t;

    bbc_thermal_init(&t);
    CHECK(bbc_thermal_power_new(&t, 0) == 0);
    CHECK(bbc_thermal_power_new(&t, BBC_THROTTLE_UNDERVOLT) == BBC_THROTTLE_UNDERVOLT);
    /* Held: announced once. */
    CHECK(bbc_thermal_power_new(&t, BBC_THROTTLE_UNDERVOLT) == 0);
    /* A second condition is new on its own. */
    CHECK(bbc_thermal_power_new(&t, BBC_THROTTLE_UNDERVOLT | BBC_THROTTLE_HOT) ==
          BBC_THROTTLE_HOT);
    /* Cleared, then back: announced again. */
    CHECK(bbc_thermal_power_new(&t, 0) == 0);
    CHECK(bbc_thermal_power_new(&t, BBC_THROTTLE_UNDERVOLT) == BBC_THROTTLE_UNDERVOLT);
    /* The "has occurred" bits (16 and up) are history, not a condition. */
    bbc_thermal_init(&t);
    CHECK(bbc_thermal_power_new(&t, 0x50000u) == 0);
}

static void test_flag_text(void)
{
    CHECK(bbc_thermal_flag_text(BBC_THROTTLE_UNDERVOLT) != 0);
    CHECK(bbc_thermal_flag_text(BBC_THROTTLE_CAPPED) != 0);
    CHECK(bbc_thermal_flag_text(BBC_THROTTLE_HOT) != 0);
    CHECK(bbc_thermal_flag_text(BBC_THROTTLE_SOFT) != 0);
    CHECK(bbc_thermal_flag_text(0) == 0);
    CHECK(bbc_thermal_flag_text(0x10) == 0);
    CHECK(bbc_thermal_flag_text(BBC_THROTTLE_UNDERVOLT)[0] == 'U');
}

int main(void)
{
    test_power_flags();
    test_flag_text();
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
