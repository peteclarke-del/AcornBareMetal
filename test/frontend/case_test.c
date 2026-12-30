/* Unit tests for the case presets. */
#include "bbc_case.h"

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

static void test_names(void)
{
    bbc_case_preset_t p = BBC_CASE_NONE;

    for (int i = 0; i < BBC_CASE_PRESETS; i++) {
        CHECK(bbc_case_preset_from_name(bbc_case_preset_name(i), &p));
        CHECK((int)p == i);
    }
    CHECK(bbc_case_preset_from_name("MegaPi", &p) && p == BBC_CASE_RETROFLAG);
    CHECK(bbc_case_preset_from_name("nespi4", &p) && p == BBC_CASE_RETROFLAG);
    CHECK(bbc_case_preset_from_name("naspi", &p) && p == BBC_CASE_GEEKWORM_XC1);
    CHECK(bbc_case_preset_from_name("argon", &p) && p == BBC_CASE_ARGON_ONE);
    p = BBC_CASE_PI5;
    CHECK(!bbc_case_preset_from_name("bogus", &p) && p == BBC_CASE_PI5);
    CHECK(!bbc_case_preset_from_name("", &p));
    CHECK(!bbc_case_preset_from_name("retro", &p));
}

static void test_none(void)
{
    bbc_case_settings_t s;

    bbc_case_defaults(&s);
    CHECK(s.preset == BBC_CASE_NONE);
    CHECK(s.power.pin == BBC_CASE_NO_PIN && s.reset.pin == BBC_CASE_NO_PIN);
    CHECK(s.hold.pin == BBC_CASE_NO_PIN && s.hold2.pin == BBC_CASE_NO_PIN);
    CHECK(s.led.pin == BBC_CASE_NO_PIN);
    CHECK(bbc_case_preset_fan_pin(BBC_CASE_NONE) == BBC_FAN_NO_PIN);
}

static void test_retroflag(void)
{
    bbc_case_settings_t s;

    bbc_case_preset_fill(BBC_CASE_RETROFLAG, &s);
    CHECK(s.power.pin == 3 && !s.power.active_high);
    CHECK(s.reset.pin == 2 && !s.reset.active_high);
    CHECK(s.hold.pin == 4 && s.hold.active_high);
    CHECK(s.led.pin == 14 && s.led.active_high);
    CHECK(bbc_case_power_mode(&s) == BBC_CASE_POWER_LATCHING);
    CHECK(s.reset_short == BBC_CASE_SHORT_BREAK);
    CHECK(s.reset_long == BBC_CASE_LONG_RESET);
}

static void test_others(void)
{
    bbc_case_settings_t s;

    bbc_case_preset_fill(BBC_CASE_RETROFLAG_GPI, &s);
    CHECK(s.power.pin == 26 && s.hold.pin == 27 && s.reset.pin == BBC_CASE_NO_PIN);
    bbc_case_preset_fill(BBC_CASE_GEEKWORM_XC1, &s);
    CHECK(s.power.pin == 4 && s.power.active_high);
    CHECK(s.hold.pin == 17 && s.hold2.pin == 27);
    CHECK(bbc_case_power_mode(&s) == BBC_CASE_POWER_MOMENTARY);
    CHECK(bbc_case_preset_fan_pin(BBC_CASE_GEEKWORM_XC1) == 18);
    bbc_case_preset_fill(BBC_CASE_ARGON_ONE, &s);
    CHECK(s.power.pin == 4 && s.hold.pin == BBC_CASE_NO_PIN);
    CHECK(bbc_case_preset_fan_pin(BBC_CASE_PI5) == BBC_FAN_PI5_PIN);
    bbc_case_preset_fill(BBC_CASE_CUSTOM, &s);
    CHECK(s.preset == BBC_CASE_CUSTOM && s.power.pin == BBC_CASE_NO_PIN);
    CHECK(bbc_case_power_mode(&s) == BBC_CASE_POWER_MOMENTARY);
    s.power_mode = BBC_CASE_POWER_LATCHING;
    CHECK(bbc_case_power_mode(&s) == BBC_CASE_POWER_LATCHING);
    bbc_case_preset_fill((bbc_case_preset_t)99, &s);
    CHECK(s.preset == BBC_CASE_NONE);
}

int main(void)
{
    test_names();
    test_none();
    test_retroflag();
    test_others();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("case ok\n");
    return 0;
}
