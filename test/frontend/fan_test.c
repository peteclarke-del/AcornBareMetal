/* Unit tests for the fan pin rules and the on/off hysteresis. */
#include "bbc_fan.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static void test_pins(void)
{
    CHECK(bbc_fan_pin_refusal(14, 0) == NULL);
    CHECK(bbc_fan_pin_refusal(4, 0) == NULL);
    CHECK(bbc_fan_pin_refusal(27, 0) == NULL);
    CHECK(bbc_fan_pin_refusal(0, 0) != NULL);
    CHECK(bbc_fan_pin_refusal(2, 0) != NULL);
    CHECK(bbc_fan_pin_refusal(3, 0) != NULL);
    CHECK(bbc_fan_pin_refusal(15, 0) != NULL);
    CHECK(bbc_fan_pin_refusal(9, 0) != NULL);
    CHECK(bbc_fan_pin_refusal(18, 0) == NULL);
    CHECK(bbc_fan_pin_refusal(19, 0) == NULL);
    CHECK(bbc_fan_pin_refusal(28, 0) != NULL);
    CHECK(bbc_fan_pin_refusal(-2, 0) != NULL);
    CHECK(bbc_fan_pin_refusal(45, 0) != NULL);
    CHECK(bbc_fan_pin_refusal(45, 1) == NULL);
    CHECK(bbc_fan_pin_refusal(14, 1) != NULL);
    CHECK(bbc_fan_takes_serial(14) && !bbc_fan_takes_serial(4));
    CHECK(bbc_fan_menu_pins(0) == 18 && bbc_fan_menu_pin(0, 0) == 4);
    CHECK(bbc_fan_menu_pins(1) == 1 && bbc_fan_menu_pin(0, 1) == 45);
    CHECK(bbc_fan_menu_pin(18, 0) == BBC_FAN_NO_PIN);
    for (int i = 0; i < bbc_fan_menu_pins(0); i++) {
        CHECK(bbc_fan_pin_refusal(bbc_fan_menu_pin(i, 0), 0) == NULL);
    }
}

static void test_temps(void)
{
    CHECK(bbc_fan_temps_ok(60, 50));
    CHECK(!bbc_fan_temps_ok(50, 50));
    CHECK(!bbc_fan_temps_ok(50, 60));
    CHECK(!bbc_fan_temps_ok(90, 50));
    CHECK(!bbc_fan_temps_ok(20, 10));
}

static void test_active(void)
{
    bbc_fan_settings_t s;

    bbc_fan_defaults(&s);
    CHECK(s.pin == BBC_FAN_NO_PIN && s.active_high && s.on_c == 60 && s.off_c == 50);
    s.pin = 4;
    CHECK(bbc_fan_active_high(&s));
    s.active_high = 0;
    CHECK(!bbc_fan_active_high(&s));
    s.pin = 45;
    s.active_high = 1;
    CHECK(!bbc_fan_active_high(&s));
}

static void test_hysteresis(void)
{
    bbc_fan_settings_t s;
    bbc_fan_t f;

    bbc_fan_defaults(&s);
    bbc_fan_init(&f);
    CHECK(f.on);
    /* A failed read keeps it running, before and after readings. */
    CHECK(bbc_fan_update(&f, &s, 0) == 0 && f.on);
    /* The first reading decides: between the limits means off. */
    CHECK(bbc_fan_update(&f, &s, 55) == 1 && !f.on);
    CHECK(bbc_fan_update(&f, &s, 59) == 0 && !f.on);
    CHECK(bbc_fan_update(&f, &s, 60) == 1 && f.on);
    CHECK(bbc_fan_update(&f, &s, 55) == 0 && f.on);
    CHECK(bbc_fan_update(&f, &s, 51) == 0 && f.on);
    CHECK(bbc_fan_update(&f, &s, 50) == 1 && !f.on);
    CHECK(bbc_fan_update(&f, &s, 0) == 1 && f.on);
    CHECK(bbc_fan_update(&f, &s, 45) == 1 && !f.on);
    bbc_fan_init(&f);
    CHECK(bbc_fan_update(&f, &s, 70) == 0 && f.on);
}

int main(void)
{
    test_pins();
    test_temps();
    test_active();
    test_hysteresis();
    if (failures == 0) {
        printf("fan: ok\n");
    }
    return failures != 0;
}
