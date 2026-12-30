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
    CHECK(bbc_case_power_mode(&s) == BBC_CASE_POWER_PULSE);
    CHECK(bbc_case_preset_fan_pin(BBC_CASE_GEEKWORM_XC1) == 18);
    bbc_case_preset_fill(BBC_CASE_ARGON_ONE, &s);
    CHECK(s.power.pin == BBC_CASE_NO_PIN && s.hold.pin == BBC_CASE_NO_PIN);
    CHECK(bbc_case_preset_fan_pin(BBC_CASE_PI5) == BBC_FAN_PI5_PIN);
    bbc_case_preset_fill(BBC_CASE_CUSTOM, &s);
    CHECK(s.preset == BBC_CASE_CUSTOM && s.power.pin == BBC_CASE_NO_PIN);
    CHECK(bbc_case_power_mode(&s) == BBC_CASE_POWER_MOMENTARY);
    s.power_mode = BBC_CASE_POWER_LATCHING;
    CHECK(bbc_case_power_mode(&s) == BBC_CASE_POWER_LATCHING);
    bbc_case_preset_fill((bbc_case_preset_t)99, &s);
    CHECK(s.preset == BBC_CASE_NONE);
}

/* Run the steps at 5 ms from t0 for ms, returning the first action seen. */
static bbc_case_action_t run(bbc_case_state_t *st, const bbc_case_settings_t *s,
                             unsigned *now, unsigned ms, unsigned levels)
{
    bbc_case_action_t first = BBC_CASE_ACT_NONE;

    for (unsigned end = *now + ms; *now < end; *now += 5) {
        bbc_case_action_t a = bbc_case_step(st, s, *now, levels);

        if (a != BBC_CASE_ACT_NONE && first == BBC_CASE_ACT_NONE) {
            first = a;
        }
    }
    return first;
}

static void test_reset(void)
{
    bbc_case_settings_t s;
    bbc_case_state_t st;
    unsigned t = 1000;

    bbc_case_preset_fill(BBC_CASE_RETROFLAG, &s); /* reset pin 2, active low */
    bbc_case_init(&st);
    CHECK(run(&st, &s, &t, 100, BBC_CASE_IN_RESET | BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    /* A short press: BREAK down on press, up on release. */
    CHECK(run(&st, &s, &t, 5, BBC_CASE_IN_POWER) == BBC_CASE_ACT_BREAK_DOWN);
    CHECK(run(&st, &s, &t, 300, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 5, BBC_CASE_IN_RESET | BBC_CASE_IN_POWER) == BBC_CASE_ACT_BREAK_UP);
    /* Held: BREAK down, then a power-on reset once, nothing on release. */
    CHECK(run(&st, &s, &t, 5, BBC_CASE_IN_POWER) == BBC_CASE_ACT_BREAK_DOWN);
    CHECK(run(&st, &s, &t, 1100, BBC_CASE_IN_POWER) == BBC_CASE_ACT_POWER_ON_RESET);
    CHECK(run(&st, &s, &t, 3000, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 50, BBC_CASE_IN_RESET | BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);

    /* Short press set to none; long press still resets. */
    s.reset_short = BBC_CASE_SHORT_NONE;
    bbc_case_init(&st);
    CHECK(run(&st, &s, &t, 5, BBC_CASE_IN_RESET | BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 300, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 5, BBC_CASE_IN_RESET | BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 1100, BBC_CASE_IN_POWER) == BBC_CASE_ACT_POWER_ON_RESET);

    /* Long press set to none: BREAK stays down until release. */
    s.reset_short = BBC_CASE_SHORT_BREAK;
    s.reset_long = BBC_CASE_LONG_NONE;
    bbc_case_init(&st);
    run(&st, &s, &t, 20, BBC_CASE_IN_RESET | BBC_CASE_IN_POWER);
    CHECK(run(&st, &s, &t, 5, BBC_CASE_IN_POWER) == BBC_CASE_ACT_BREAK_DOWN);
    CHECK(run(&st, &s, &t, 2500, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 5, BBC_CASE_IN_RESET | BBC_CASE_IN_POWER) == BBC_CASE_ACT_BREAK_UP);

    /* No reset pin: nothing. */
    bbc_case_preset_fill(BBC_CASE_GEEKWORM_XC1, &s);
    bbc_case_init(&st);
    CHECK(run(&st, &s, &t, 3000, 0) == BBC_CASE_ACT_NONE);
}

static void test_power_latching(void)
{
    bbc_case_settings_t s;
    bbc_case_state_t st;
    unsigned t = 0;

    bbc_case_preset_fill(BBC_CASE_RETROFLAG, &s);
    /* Switch on (high) at boot: no action until it changes. */
    bbc_case_init(&st);
    CHECK(run(&st, &s, &t, 5000, BBC_CASE_IN_POWER | BBC_CASE_IN_RESET) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 20, BBC_CASE_IN_RESET) == BBC_CASE_ACT_SHUTDOWN);
    CHECK(run(&st, &s, &t, 1000, 0) == BBC_CASE_ACT_NONE); /* once only */
    CHECK(!bbc_case_led(&st, t, 0));

    /* A switch already in the other position at boot is its rest level. */
    bbc_case_init(&st);
    t = 0;
    CHECK(run(&st, &s, &t, 5000, BBC_CASE_IN_RESET) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 20, BBC_CASE_IN_RESET | BBC_CASE_IN_POWER) == BBC_CASE_ACT_SHUTDOWN);

    /* A change inside the settle time is not seen. */
    bbc_case_init(&st);
    t = 0;
    /* The level moves from low to high inside the settle time: rest is high. */
    CHECK(run(&st, &s, &t, 30, BBC_CASE_IN_RESET) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 1000, BBC_CASE_IN_POWER | BBC_CASE_IN_RESET) == BBC_CASE_ACT_NONE);
}

static void test_power_momentary(void)
{
    bbc_case_settings_t s;
    bbc_case_state_t st;
    unsigned t = 0;

    bbc_case_preset_fill(BBC_CASE_GEEKWORM_XC1, &s); /* pin 4, active high */
    s.power_mode = BBC_CASE_POWER_MOMENTARY;
    bbc_case_init(&st);
    CHECK(run(&st, &s, &t, 2000, 0) == BBC_CASE_ACT_NONE);
    /* A glitch and a short pulse do nothing. */
    CHECK(run(&st, &s, &t, 200, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 1000, 0) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 495, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 100, 0) == BBC_CASE_ACT_NONE);
    /* Held long enough. */
    CHECK(run(&st, &s, &t, 700, BBC_CASE_IN_POWER) == BBC_CASE_ACT_SHUTDOWN);
    CHECK(run(&st, &s, &t, 1000, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);

    /* Active low button. */
    s.power.active_high = 0;
    bbc_case_init(&st);
    t = 0;
    CHECK(run(&st, &s, &t, 1000, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 700, 0) == BBC_CASE_ACT_SHUTDOWN);

    /* No power pin: never. */
    s.power.pin = BBC_CASE_NO_PIN;
    bbc_case_init(&st);
    CHECK(run(&st, &s, &t, 3000, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
}

static void test_power_pulse(void)
{
    bbc_case_settings_t s;
    bbc_case_state_t st;
    unsigned t = 0;

    bbc_case_preset_fill(BBC_CASE_GEEKWORM_XC1, &s);
    bbc_case_init(&st);
    CHECK(run(&st, &s, &t, 1000, 0) == BBC_CASE_ACT_NONE);
    /* Under 200 ms is noise. */
    CHECK(run(&st, &s, &t, 100, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 100, 0) == BBC_CASE_ACT_NONE);
    /* 200 to 600 ms is a reboot request, acted on at release. */
    CHECK(run(&st, &s, &t, 400, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 100, 0) == BBC_CASE_ACT_POWER_ON_RESET);
    /* A 500 ms press is not a shutdown. */
    CHECK(run(&st, &s, &t, 500, BBC_CASE_IN_POWER) == BBC_CASE_ACT_NONE);
    CHECK(run(&st, &s, &t, 100, 0) == BBC_CASE_ACT_POWER_ON_RESET);
    /* Past 600 ms shuts down while still held, and once. */
    CHECK(run(&st, &s, &t, 700, BBC_CASE_IN_POWER) == BBC_CASE_ACT_SHUTDOWN);
    CHECK(run(&st, &s, &t, 700, 0) == BBC_CASE_ACT_NONE);
}

static void test_hold_outputs(void)
{
    bbc_case_settings_t s;

    /* RetroFlag: the latch is held while running and dropped to cut power. */
    bbc_case_preset_fill(BBC_CASE_RETROFLAG, &s);
    CHECK(bbc_case_hold_active(&s, 0, BBC_CASE_PHASE_RUN) == 1);
    CHECK(bbc_case_hold_active(&s, 0, BBC_CASE_PHASE_CUT) == 0);
    CHECK(bbc_case_hold_active(&s, 1, BBC_CASE_PHASE_CUT) == 0);
    /* X-C1: 17 drops to say the board has stopped; 27 is low until the cut,
     * then pulses high. */
    bbc_case_preset_fill(BBC_CASE_GEEKWORM_XC1, &s);
    CHECK(bbc_case_hold_active(&s, 0, BBC_CASE_PHASE_RUN) == 1);
    CHECK(bbc_case_hold_active(&s, 1, BBC_CASE_PHASE_RUN) == 0);
    CHECK(bbc_case_hold_active(&s, 0, BBC_CASE_PHASE_CUT) == 0);
    CHECK(bbc_case_hold_active(&s, 1, BBC_CASE_PHASE_CUT) == 1);
}

static void test_led(void)
{
    bbc_case_state_t st;
    int on = 0, off = 0;

    bbc_case_init(&st);
    CHECK(bbc_case_led(&st, 0, 0) && bbc_case_led(&st, 130, 0));
    for (unsigned t = 0; t < 1000; t += 5) {
        if (bbc_case_led(&st, t, 1)) {
            on++;
        } else {
            off++;
        }
    }
    CHECK(on == off);
}

static void test_check(void)
{
    bbc_case_settings_t s;
    bbc_fan_settings_t fan;
    bbc_case_check_t c;

    bbc_fan_defaults(&fan);
    bbc_case_defaults(&s);
    CHECK(bbc_case_check(&s, &fan, 0, 0, &c) == 0 && c.refused == 0);

    /* Every preset is clean on a Pi 3 or Pi 4, except the Pi 5 one. */
    for (int p = 0; p < BBC_CASE_PRESETS; p++) {
        bbc_case_preset_fill((bbc_case_preset_t)p, &s);
        fan.pin = bbc_case_preset_fan_pin((bbc_case_preset_t)p);
        CHECK(bbc_case_check(&s, &fan, 0, 0, &c) == (p == BBC_CASE_PI5 ? 1 : 0));
    }
    fan.pin = BBC_FAN_PI5_PIN;
    bbc_case_preset_fill(BBC_CASE_PI5, &s);
    CHECK(bbc_case_check(&s, &fan, 1, 0, &c) == 0);
    bbc_case_preset_fill(BBC_CASE_RETROFLAG, &s);
    fan.pin = BBC_FAN_NO_PIN;
    CHECK(bbc_case_check(&s, &fan, 1, 0, &c) == 4); /* power, reset, hold, LED */

    /* The fan keeps a pin the case also asks for; the case user is refused. */
    fan.pin = 14;
    CHECK(bbc_case_check(&s, &fan, 0, 0, &c) == 1);
    CHECK(c.refused == (1u << BBC_CASE_USER_LED));
    CHECK(strcmp(c.why[BBC_CASE_USER_LED], "GPIO 14: case LED and fan") == 0);

    /* Two case users on one pin: the later one is refused. */
    fan.pin = BBC_FAN_NO_PIN;
    bbc_case_preset_fill(BBC_CASE_CUSTOM, &s);
    s.power.pin = 5;
    s.reset.pin = 5;
    s.hold.pin = 6;
    CHECK(bbc_case_check(&s, &fan, 0, 0, &c) == 1);
    CHECK(c.refused == (1u << BBC_CASE_USER_RESET));
    CHECK(strcmp(c.why[BBC_CASE_USER_RESET], "GPIO 5: case reset button and case power button") == 0);

    /* Pins the table forbids. */
    s.power.pin = 0;
    s.reset.pin = 15;
    s.hold.pin = 9;
    CHECK(bbc_case_check(&s, &fan, 0, 0, &c) == 3);
    CHECK(strncmp(c.why[BBC_CASE_USER_POWER], "GPIO 0 (case power button): ", 28) == 0);

    /* DPI video takes pins from the case. */
    bbc_case_preset_fill(BBC_CASE_GEEKWORM_XC1, &s);
    fan.pin = 18;
    CHECK(bbc_case_check(&s, &fan, 0, 0, &c) == 0);
    CHECK(bbc_case_check(&s, &fan, 0, 5, &c) == 3); /* 4, 17 and 18 are DPI pins */
    CHECK(strcmp(c.why[BBC_CASE_USER_HOLD], "GPIO 17: case power hold and DPI video") == 0);
}

static void test_sim(void)
{
    bbc_case_settings_t s;
    bbc_case_sim_t sim;
    bbc_case_action_t acts[4];

    bbc_case_preset_fill(BBC_CASE_RETROFLAG, &s);
    bbc_case_sim_init(&sim, &s);
    CHECK(bbc_case_sim_input(&sim, &s, BBC_CASE_IN_RESET, 1, 0, acts, 4) == 1 &&
          acts[0] == BBC_CASE_ACT_BREAK_DOWN);
    CHECK(bbc_case_sim_input(&sim, &s, BBC_CASE_IN_RESET, 0, 0, acts, 4) == 1 &&
          acts[0] == BBC_CASE_ACT_BREAK_UP);
    CHECK(bbc_case_sim_input(&sim, &s, BBC_CASE_IN_RESET, 1, 1200, acts, 4) == 2 &&
          acts[0] == BBC_CASE_ACT_BREAK_DOWN && acts[1] == BBC_CASE_ACT_POWER_ON_RESET);
    CHECK(bbc_case_sim_input(&sim, &s, BBC_CASE_IN_RESET, 0, 0, acts, 4) == 0);
    /* The slide switch moves. */
    CHECK(bbc_case_sim_input(&sim, &s, BBC_CASE_IN_POWER, 1, 0, acts, 4) == 1 &&
          acts[0] == BBC_CASE_ACT_SHUTDOWN);
    /* A button held. */
    bbc_case_preset_fill(BBC_CASE_GEEKWORM_XC1, &s);
    bbc_case_sim_init(&sim, &s);
    CHECK(bbc_case_sim_input(&sim, &s, BBC_CASE_IN_POWER, 1, 300, acts, 4) == 0);
    CHECK(bbc_case_sim_input(&sim, &s, BBC_CASE_IN_POWER, 1, 400, acts, 4) == 1 &&
          acts[0] == BBC_CASE_ACT_SHUTDOWN);
}

int main(void)
{
    test_names();
    test_none();
    test_retroflag();
    test_others();
    test_reset();
    test_power_latching();
    test_power_momentary();
    test_power_pulse();
    test_hold_outputs();
    test_led();
    test_check();
    test_sim();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("case ok\n");
    return 0;
}
