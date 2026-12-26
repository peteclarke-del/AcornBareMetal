#include "bbc_joy.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void test_buttons(void)
{
    CHECK(bbc_joy_button_find("a") == BBC_PAD_A);
    CHECK(bbc_joy_button_find("START") == BBC_PAD_START);
    CHECK(bbc_joy_button_find("r3") == BBC_PAD_R3);
    CHECK(bbc_joy_button_find("rbx") == -1 && bbc_joy_button_find("") == -1);
    for (int i = 0; i < BBC_PAD_BUTTONS; i++)
    {
        CHECK(bbc_joy_button_find(bbc_joy_button_name(i)) == i);
    }
}

static void test_key_names(void)
{
    char buf[BBC_JOY_NAME_MAX];

    CHECK(strcmp(bbc_joy_usage_name(0x04, buf), "a") == 0);
    CHECK(strcmp(bbc_joy_usage_name(0x27, buf), "0") == 0);
    CHECK(strcmp(bbc_joy_usage_name(0x45, buf), "f12") == 0);
    CHECK(strcmp(bbc_joy_usage_name(0x3A, buf), "f1") == 0);
    CHECK(bbc_joy_usage_name(0x01, buf) == NULL);
    CHECK(bbc_joy_usage_find("RCtrl") == 0xE4);
    CHECK(bbc_joy_usage_find("up") == 0x52 && bbc_joy_usage_find("z") == 0x1D);
    CHECK(bbc_joy_usage_find("f10") == 0x43);
    {
        unsigned u = 0, n = 0;

        /* The cycle visits each named key once and ends at no key. */
        do {
            u = bbc_joy_usage_next(u);
            n++;
        } while (u != 0 && n < 300);
        CHECK(n > 50 && n < 300);
        CHECK(bbc_joy_usage_next(0) == 0x04);
    }
    CHECK(bbc_joy_usage_find("nothing") == 0 && bbc_joy_usage_find("") == 0);
    for (unsigned u = 1; u < 256u; u++)
    {
        const char *n = bbc_joy_usage_name(u, buf);

        CHECK(n == NULL || bbc_joy_usage_find(n) == u);
    }
}

static void test_padkeys(void)
{
    bbc_joy_padkeys_t p;
    uint8_t usage[BBC_JOY_PADKEYS];

    memset(&p, 0, sizeof(p));
    CHECK(bbc_joy_padkeys_set(&p, BBC_PAD_X, 0x2C) == 0 && p.count == 1);
    CHECK(bbc_joy_padkeys_set(&p, BBC_PAD_Y, 0x28) == 0 && p.count == 2);
    CHECK(bbc_joy_padkeys_set(&p, BBC_PAD_X, 0x04) == 0 && p.count == 2);
    CHECK(bbc_joy_padkeys_usages(&p, 0, usage) == 0);
    CHECK(bbc_joy_padkeys_usages(&p, 1u << BBC_PAD_X, usage) == 1 &&
          usage[0] == 0x04);
    CHECK(bbc_joy_padkeys_usages(&p, 1u << BBC_PAD_X | 1u << BBC_PAD_Y,
                                 usage) == 2);
    /* Two buttons on one key press it once. */
    CHECK(bbc_joy_padkeys_set(&p, BBC_PAD_Y, 0x04) == 0);
    CHECK(bbc_joy_padkeys_usages(&p, 1u << BBC_PAD_X | 1u << BBC_PAD_Y,
                                 usage) == 1);
    CHECK(bbc_joy_padkeys_set(&p, BBC_PAD_X, 0) == 0 && p.count == 1);
    CHECK(bbc_joy_padkeys_set(&p, BBC_PAD_RB, 0) == 0 && p.count == 1);
    for (int i = 0; i < BBC_PAD_BUTTONS; i++)
    {
        CHECK(bbc_joy_padkeys_set(&p, i, 0x05) == 0);
    }
    CHECK(p.count == BBC_PAD_BUTTONS);
}

static void test_dead_zone(void)
{
    bbc_joy_config_t c;
    bbc_pad_t pad;
    joy_stick_t s;

    bbc_joy_config_defaults(&c);
    memset(&pad, 0, sizeof(pad));
    pad.present = 1;
    pad.lx = 4915;      /* 15 percent: still inside */
    pad.ly = -4916;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x == 0);
    CHECK(s.y == -1);
    pad.lx = 32767;
    pad.ly = -32768;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x == 32767 && s.y == -32767);
    pad.lx = 18000;     /* halfway between the zone and full travel */
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x > 15000 && s.x < 16000);
    c.deadzone = 0;
    pad.lx = 100;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x == 100);
}

static void test_sources(void)
{
    bbc_joy_config_t c;
    bbc_pad_t pad;
    joy_stick_t s;

    bbc_joy_config_defaults(&c);
    memset(&pad, 0, sizeof(pad));
    pad.present = 1;
    pad.hat = BBC_PAD_HAT_LEFT | BBC_PAD_HAT_DOWN;
    pad.lx = 30000;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x == -32768 && s.y == 32767);       /* both: the d-pad wins */
    c.source = BBC_JOY_SRC_STICK;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x > 20000 && s.y == 0);
    c.source = BBC_JOY_SRC_DPAD;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x == -32768 && s.y == 32767);
    pad.hat = 0;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x == 0 && s.y == 0);
}

static void test_invert_and_fire(void)
{
    bbc_joy_config_t c;
    bbc_pad_t pad;
    joy_stick_t s;

    bbc_joy_config_defaults(&c);
    c.invert_x[1] = 1;
    c.fire2 = BBC_PAD_X;
    memset(&pad, 0, sizeof(pad));
    pad.present = 1;
    pad.hat = BBC_PAD_HAT_RIGHT;
    pad.buttons = 1u << BBC_PAD_A;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x == 32767 && s.buttons == JOY_FIRE1);
    bbc_joy_stick_from_pad(&c, 1, &pad, &s);
    CHECK(s.x == -32767 && s.buttons == JOY_FIRE1);
    pad.hat = BBC_PAD_HAT_LEFT;
    bbc_joy_stick_from_pad(&c, 1, &pad, &s);
    CHECK(s.x == 32767);                        /* -32768 flips and clamps */
    pad.buttons = (1u << BBC_PAD_X) | (1u << BBC_PAD_B);
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.buttons == JOY_FIRE2);
    c.fire1 = -1;
    pad.buttons = 1u << BBC_PAD_A;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.buttons == 0);
    pad.present = 0;
    bbc_joy_stick_from_pad(&c, 0, &pad, &s);
    CHECK(s.x == 0 && s.y == 0 && s.buttons == 0);
}

static void test_keys(void)
{
    bbc_joy_keys_t k;
    uint8_t keys[6] = {0x04, 0x52, 0x4F, 0, 0, 0};
    uint8_t mods = 0x10 | 0x02;     /* right Ctrl and left Shift */
    joy_stick_t s;

    bbc_joy_keys_defaults(&k);
    bbc_joy_keys_stick(&k, keys, mods, &s);
    CHECK(s.x == 32767 && s.y == -32768 && s.buttons == JOY_FIRE1);
    keys[2] = 0x50;                 /* left with right: cancel */
    keys[3] = 0x4F;
    bbc_joy_keys_stick(&k, keys, 0x40, &s);
    CHECK(s.x == 0 && s.buttons == JOY_FIRE2);
    bbc_joy_keys_strip(&k, keys, &mods);
    CHECK(keys[0] == 0x04 && keys[1] == 0 && keys[2] == 0 && keys[3] == 0);
    CHECK(mods == 0x02);
    memset(keys, 0, sizeof(keys));
    bbc_joy_keys_stick(&k, keys, 0, &s);
    CHECK(s.x == 0 && s.y == 0 && s.buttons == 0);
    k.up = 0;                       /* an unbound direction never fires */
    memset(keys, 0, sizeof(keys));
    bbc_joy_keys_stick(&k, keys, 0, &s);
    CHECK(s.y == 0);
}

static void test_nav(void)
{
    bbc_joy_nav_t st;
    bbc_pad_t pad;
    int start = 0;

    memset(&st, 0, sizeof(st));
    memset(&pad, 0, sizeof(pad));
    pad.present = 1;
    CHECK(bbc_joy_nav(&st, &pad, 0, &start) == BBC_JOY_NAV_NONE && !start);
    /* A press gives one key, then repeats after the delay and then fast. */
    pad.hat = BBC_PAD_HAT_DOWN;
    CHECK(bbc_joy_nav(&st, &pad, 1000, &start) == BBC_JOY_NAV_DOWN);
    CHECK(bbc_joy_nav(&st, &pad, 300000, &start) == BBC_JOY_NAV_NONE);
    CHECK(bbc_joy_nav(&st, &pad, 401000, &start) == BBC_JOY_NAV_DOWN);
    CHECK(bbc_joy_nav(&st, &pad, 450000, &start) == BBC_JOY_NAV_NONE);
    CHECK(bbc_joy_nav(&st, &pad, 501000, &start) == BBC_JOY_NAV_DOWN);
    /* Changing direction is a new press; letting go stops the repeat. */
    pad.hat = 0;
    pad.lx = 20000;
    CHECK(bbc_joy_nav(&st, &pad, 502000, &start) == BBC_JOY_NAV_RIGHT);
    pad.lx = 10000;
    CHECK(bbc_joy_nav(&st, &pad, 1000000, &start) == BBC_JOY_NAV_NONE);
    pad.ly = -20000;
    CHECK(bbc_joy_nav(&st, &pad, 1001000, &start) == BBC_JOY_NAV_UP);
    pad.ly = 0;
    /* Buttons act once on the press. */
    pad.buttons = 1u << BBC_PAD_A;
    CHECK(bbc_joy_nav(&st, &pad, 2000000, &start) == BBC_JOY_NAV_ENTER);
    CHECK(bbc_joy_nav(&st, &pad, 2100000, &start) == BBC_JOY_NAV_NONE);
    pad.buttons = 1u << BBC_PAD_B;
    CHECK(bbc_joy_nav(&st, &pad, 2200000, &start) == BBC_JOY_NAV_BACK);
    pad.buttons = 1u << BBC_PAD_START;
    CHECK(bbc_joy_nav(&st, &pad, 2300000, &start) == BBC_JOY_NAV_NONE && start);
    CHECK(bbc_joy_nav(&st, &pad, 2400000, &start) == BBC_JOY_NAV_NONE && !start);
    /* A direction held long enough to repeat does not fire when Start lands,
     * and repeats from the press. */
    memset(&pad, 0, sizeof(pad));
    pad.present = 1;
    pad.hat = BBC_PAD_HAT_DOWN;
    CHECK(bbc_joy_nav(&st, &pad, 3000000, &start) == BBC_JOY_NAV_DOWN);
    pad.buttons = 1u << BBC_PAD_START;
    CHECK(bbc_joy_nav(&st, &pad, 4000000, &start) == BBC_JOY_NAV_NONE && start);
    pad.buttons = 0;
    CHECK(bbc_joy_nav(&st, &pad, 4100000, &start) == BBC_JOY_NAV_NONE);
    CHECK(bbc_joy_nav(&st, &pad, 4500000, &start) == BBC_JOY_NAV_DOWN);
}

static void test_hid(void)
{
    bbc_pad_t pad;
    int hat = 2;
    int none = 8;

    bbc_pad_from_hid(&pad, 0x03u, &hat, 1);
    CHECK(pad.buttons == ((1u << BBC_PAD_A) | (1u << BBC_PAD_B)));
    CHECK(pad.hat == BBC_PAD_HAT_RIGHT);
    bbc_pad_from_hid(&pad, 0x80u, &none, 1);
    CHECK(pad.buttons == (1u << BBC_PAD_START) && pad.hat == 0);
    hat = 7;
    bbc_pad_from_hid(&pad, 0, &hat, 1);
    CHECK(pad.hat == (BBC_PAD_HAT_UP | BBC_PAD_HAT_LEFT));
    bbc_pad_from_hid(&pad, 0xF000u, &hat, 0);
    CHECK(pad.buttons == 0 && pad.hat == 0);
}

int main(void)
{
    test_hid();
    test_nav();
    test_buttons();
    test_padkeys();
    test_key_names();
    test_dead_zone();
    test_sources();
    test_invert_and_fire();
    test_keys();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("joy tests passed\n");
    return 0;
}
