/* Unit tests for the display option cost rule. */
#include "bbc_cost.h"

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

static int fits(bbc_host_family_t f, bbc_picture_t p, bbc_display_t s)
{
    bbc_host_t h;

    bbc_host_make(&h, f, 0);
    return bbc_cost_fits(&h, p, s, BBC_STATUSBAR_OFF);
}

static void test_free_options(void)
{
    /* Nothing that costs nothing is ever held back, even on a board whose
     * budget is under the base cost. */
    for (unsigned f = 0; f < BBC_HOST_FAMILIES; f++) {
        CHECK(fits((bbc_host_family_t)f, BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC));
    }
    CHECK(bbc_cost_picture_k(BBC_PICTURE_4_3) == 0u);
    CHECK(bbc_cost_display_k(BBC_DISPLAY_GENERIC) == 0u);
}

static void test_each_family(void)
{
    /* Stretch and whole numbers need a Pi 3 (measured on a 3B+ at 1.4 GHz). */
    for (unsigned p = BBC_PICTURE_STRETCH; p < BBC_PICTURE_COUNT; p++) {
        CHECK(!fits(BBC_HOST_UNKNOWN, (bbc_picture_t)p, BBC_DISPLAY_GENERIC));
        CHECK(!fits(BBC_HOST_ZERO2W, (bbc_picture_t)p, BBC_DISPLAY_GENERIC));
        CHECK(fits(BBC_HOST_PI3, (bbc_picture_t)p, BBC_DISPLAY_GENERIC));
        CHECK(fits(BBC_HOST_PI4, (bbc_picture_t)p, BBC_DISPLAY_GENERIC));
        CHECK(fits(BBC_HOST_PI5, (bbc_picture_t)p, BBC_DISPLAY_GENERIC));
    }
    /* Scanlines fit a Pi 3 and up, not a Zero 2 W or an unknown board. */
    for (unsigned s = BBC_DISPLAY_RGB_LIGHT; s <= BBC_DISPLAY_RGB_STRONG; s++) {
        CHECK(!fits(BBC_HOST_UNKNOWN, BBC_PICTURE_4_3, (bbc_display_t)s));
        CHECK(!fits(BBC_HOST_ZERO2W, BBC_PICTURE_4_3, (bbc_display_t)s));
        CHECK(fits(BBC_HOST_PI3, BBC_PICTURE_4_3, (bbc_display_t)s));
        CHECK(fits(BBC_HOST_PI4, BBC_PICTURE_4_3, (bbc_display_t)s));
        CHECK(fits(BBC_HOST_PI5, BBC_PICTURE_4_3, (bbc_display_t)s));
    }
    /* Monochrome adds no work, so every board has it. */
    for (unsigned s = BBC_DISPLAY_MONO_GREEN; s < BBC_DISPLAY_COUNT; s++) {
        CHECK(bbc_cost_display_k((bbc_display_t)s) == 0u);
        CHECK(fits(BBC_HOST_UNKNOWN, BBC_PICTURE_4_3, (bbc_display_t)s));
        CHECK(fits(BBC_HOST_ZERO2W, BBC_PICTURE_4_3, (bbc_display_t)s));
    }
}

static void test_combinations(void)
{
    /* The worst combination still fits a Pi 4 and a Pi 5. */
    CHECK(bbc_cost_options_k(BBC_PICTURE_STRETCH, BBC_DISPLAY_RGB_STRONG,
                         BBC_STATUSBAR_OFF) >
          bbc_cost_picture_k(BBC_PICTURE_STRETCH));
    for (unsigned p = 0; p < BBC_PICTURE_COUNT; p++) {
        for (unsigned s = 0; s < BBC_DISPLAY_COUNT; s++) {
            CHECK(fits(BBC_HOST_PI4, (bbc_picture_t)p, (bbc_display_t)s));
            CHECK(fits(BBC_HOST_PI5, (bbc_picture_t)p, (bbc_display_t)s));
        }
    }
    /* A Pi 3B+ holds stretch with strong scanlines and the bar; a Pi 3B at
     * 1.2 GHz holds neither stretch nor scanlines. */
    {
        bbc_host_t h;
        bbc_picture_t p;
        bbc_display_t s;
        bbc_statusbar_mode_t b;

        bbc_host_make(&h, BBC_HOST_PI3, 0);
        bbc_cost_effective(&h, BBC_PICTURE_STRETCH, BBC_DISPLAY_RGB_STRONG, BBC_STATUSBAR_ON, &p, &s, &b);
        CHECK(p == BBC_PICTURE_STRETCH && s == BBC_DISPLAY_RGB_STRONG && b == BBC_STATUSBAR_ON);
        bbc_host_make(&h, BBC_HOST_PI3, 1200);
        bbc_cost_effective(&h, BBC_PICTURE_STRETCH, BBC_DISPLAY_RGB_STRONG, BBC_STATUSBAR_ON, &p, &s, &b);
        CHECK(p == BBC_PICTURE_4_3 && s == BBC_DISPLAY_GENERIC);
        /* A raised Pi clock is not counted above the stock one: a Zero 2 W
         * told 1500 MHz still refuses what it refuses at 1000. */
        bbc_host_make(&h, BBC_HOST_ZERO2W, 1500);
        CHECK(!bbc_cost_fits(&h, BBC_PICTURE_STRETCH, BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF));
    }
}

static void test_effective(void)
{
    bbc_host_t h;
    bbc_picture_t p;
    bbc_display_t s;
    bbc_statusbar_mode_t b;

    bbc_host_make(&h, BBC_HOST_ZERO2W, 0);
    bbc_cost_effective(&h, BBC_PICTURE_WHOLE, BBC_DISPLAY_RGB_LIGHT, BBC_STATUSBAR_ON, &p, &s, &b);
    CHECK(p == BBC_PICTURE_4_3 && s == BBC_DISPLAY_GENERIC);
    bbc_cost_effective(&h, BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC, BBC_STATUSBAR_ON, &p, &s, &b);
    CHECK(p == BBC_PICTURE_4_3 && s == BBC_DISPLAY_GENERIC);
    bbc_host_make(&h, BBC_HOST_PI4, 0);
    bbc_cost_effective(&h, BBC_PICTURE_STRETCH, BBC_DISPLAY_RGB_STRONG, BBC_STATUSBAR_ON, &p, &s, &b);
    CHECK(p == BBC_PICTURE_STRETCH && s == BBC_DISPLAY_RGB_STRONG);
    /* A throttled Pi 4 can lose what it held at full clock. */
    bbc_host_make(&h, BBC_HOST_PI4, 500);
    bbc_cost_effective(&h, BBC_PICTURE_STRETCH, BBC_DISPLAY_GENERIC, BBC_STATUSBAR_ON, &p, &s, &b);
    CHECK(p == BBC_PICTURE_4_3);
}

static void test_needs(void)
{
    CHECK(strcmp(bbc_cost_needs(BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF),
                 "any board") == 0);
    CHECK(strcmp(bbc_cost_needs(BBC_PICTURE_STRETCH, BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF),
                 "a Pi 3 or later") == 0);
    CHECK(strcmp(bbc_cost_needs(BBC_PICTURE_4_3, BBC_DISPLAY_RGB_LIGHT, BBC_STATUSBAR_OFF),
                 "a Pi 3 or later") == 0);
    CHECK(strcmp(bbc_cost_needs(BBC_PICTURE_STRETCH, BBC_DISPLAY_RGB_STRONG, BBC_STATUSBAR_OFF),
                 "a Pi 3 or later") == 0);
}

static void test_statusbar(void)
{
    bbc_host_t h;
    bbc_picture_t p;
    bbc_display_t s;
    bbc_statusbar_mode_t b;
    bbc_cost_latch_t latch;

    CHECK(bbc_cost_statusbar_k(BBC_STATUSBAR_OFF) == 0u);
    CHECK(bbc_cost_statusbar_k(BBC_STATUSBAR_ON) > 0u);
    /* Small beside a field's budget: every board with a budget over the
     * base cost holds it, with the heaviest picture on a Pi 4. */
    for (unsigned f = BBC_HOST_PI3; f < BBC_HOST_FAMILIES; f++) {
        bbc_host_make(&h, (bbc_host_family_t)f, 0);
        CHECK(bbc_cost_fits(&h, BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                            BBC_STATUSBAR_ON));
    }
    bbc_host_make(&h, BBC_HOST_PI4, 0);
    CHECK(bbc_cost_fits(&h, BBC_PICTURE_STRETCH, BBC_DISPLAY_RGB_STRONG,
                        BBC_STATUSBAR_ACTIVITY));
    /* A board with no room drops the bar last, and reports it once. */
    bbc_host_make(&h, BBC_HOST_ZERO2W, 0);
    h.budget_k = BBC_COST_BASE_K;
    bbc_cost_effective(&h, BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                       BBC_STATUSBAR_ON, &p, &s, &b);
    CHECK(b == BBC_STATUSBAR_OFF);
    bbc_cost_latch_init(&latch);
    CHECK(bbc_cost_resolve(&h, BBC_HOST_UNKNOWN, BBC_PICTURE_4_3,
                           BBC_DISPLAY_GENERIC, BBC_STATUSBAR_ON, &latch, &p,
                           &s, &b) == BBC_COST_DROPPED_BAR);
    CHECK(bbc_cost_resolve(&h, BBC_HOST_UNKNOWN, BBC_PICTURE_4_3,
                           BBC_DISPLAY_GENERIC, BBC_STATUSBAR_ON, &latch, &p,
                           &s, &b) == 0u);
    CHECK(bbc_cost_resolve(&h, BBC_HOST_UNKNOWN, BBC_PICTURE_4_3,
                           BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF, &latch, &p,
                           &s, &b) == 0u);
    CHECK(strcmp(bbc_cost_needs(BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                BBC_STATUSBAR_ON), "a Pi 3 or later") == 0);
}

static void test_resolve(void)
{
    bbc_host_t weak, pi4;
    bbc_cost_latch_t latch;
    bbc_picture_t p;
    bbc_display_t s;
    bbc_statusbar_mode_t b;

    bbc_host_make(&weak, BBC_HOST_ZERO2W, 0);
    bbc_host_make(&pi4, BBC_HOST_PI4, 0);
    bbc_cost_latch_init(&latch);

    /* Stretch on a Zero 2 W drops to 4:3 and is reported once. */
    CHECK(bbc_cost_resolve(&weak, BBC_HOST_UNKNOWN, BBC_PICTURE_STRETCH,
                           BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF, &latch, &p, &s, &b) ==
          BBC_COST_DROPPED_PICTURE);
    CHECK(p == BBC_PICTURE_4_3 && s == BBC_DISPLAY_GENERIC);
    CHECK(bbc_cost_resolve(&weak, BBC_HOST_UNKNOWN, BBC_PICTURE_STRETCH,
                           BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF, &latch, &p, &s, &b) == 0u);
    /* A fitting choice resets the latch, so a later drop reports again. */
    CHECK(bbc_cost_resolve(&weak, BBC_HOST_UNKNOWN, BBC_PICTURE_4_3,
                           BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF, &latch, &p, &s, &b) == 0u);
    CHECK(bbc_cost_resolve(&weak, BBC_HOST_UNKNOWN, BBC_PICTURE_STRETCH,
                           BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF, &latch, &p, &s, &b) ==
          BBC_COST_DROPPED_PICTURE);
    /* The override acts as another board; a strong one keeps the choice. */
    bbc_cost_latch_init(&latch);
    CHECK(bbc_cost_resolve(&weak, BBC_HOST_PI4, BBC_PICTURE_STRETCH,
                           BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF, &latch, &p, &s, &b) == 0u);
    CHECK(p == BBC_PICTURE_STRETCH);
    /* And a weak override on a strong board drops it. */
    CHECK(bbc_cost_resolve(&pi4, BBC_HOST_ZERO2W, BBC_PICTURE_STRETCH,
                           BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF, &latch, &p, &s, &b) ==
          BBC_COST_DROPPED_PICTURE);
    CHECK(p == BBC_PICTURE_4_3);
}

static unsigned with_margin(unsigned k)
{
    return k * BBC_COST_MARGIN_X10 / 10u;
}

static void test_overclock(void)
{
    bbc_host_t h;
    bbc_cost_latch_t latch;
    bbc_overclock_t out;

    /* Off is free; the figure grows with the rate; max is judged as 2x. */
    CHECK(bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_OFF) == 0u);
    CHECK(bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_2X) > 0u);
    CHECK(bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_4X) > bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_2X));
    CHECK(bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_8X) > bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_4X));
    CHECK(bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_MAX) == bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_2X));
    bbc_host_make(&h, BBC_HOST_ZERO2W, 0);
    h.budget_k = 0u;
    CHECK(bbc_cost_overclock_fits(&h, BBC_MODEL_B, BBC_OVERCLOCK_OFF, BBC_PICTURE_4_3,
                                  BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF));
    CHECK(bbc_cost_overclock_effective(&h, BBC_MODEL_B, BBC_OVERCLOCK_8X, BBC_PICTURE_4_3,
                                       BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF) ==
          BBC_OVERCLOCK_OFF);

    /* A budget that holds 4x and not 8x: 8x drops to 4x, max stays max. */
    h.budget_k = bbc_cost_base_k(BBC_MODEL_B) + with_margin(bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_4X));
    CHECK(bbc_cost_overclock_fits(&h, BBC_MODEL_B, BBC_OVERCLOCK_4X, BBC_PICTURE_4_3,
                                  BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF));
    CHECK(!bbc_cost_overclock_fits(&h, BBC_MODEL_B, BBC_OVERCLOCK_8X, BBC_PICTURE_4_3,
                                   BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF));
    CHECK(bbc_cost_overclock_effective(&h, BBC_MODEL_B, BBC_OVERCLOCK_8X, BBC_PICTURE_4_3,
                                       BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF) ==
          BBC_OVERCLOCK_4X);
    CHECK(bbc_cost_overclock_effective(&h, BBC_MODEL_B, BBC_OVERCLOCK_MAX, BBC_PICTURE_4_3,
                                       BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF) ==
          BBC_OVERCLOCK_MAX);
    CHECK(bbc_cost_overclock_ceiling(&h, BBC_MODEL_B, BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                     BBC_STATUSBAR_OFF) >= 4u);
    CHECK(bbc_cost_overclock_ceiling(&h, BBC_MODEL_B, BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                     BBC_STATUSBAR_OFF) < 8u);

    /* The display options come first: stretch takes the room 4x needed. */
    CHECK(bbc_cost_overclock_effective(&h, BBC_MODEL_B, BBC_OVERCLOCK_4X, BBC_PICTURE_STRETCH,
                                       BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF) <
          BBC_OVERCLOCK_4X);

    /* A drop is reported once and the latch clears when the rate fits. */
    bbc_cost_latch_init(&latch);
    CHECK(bbc_cost_resolve_overclock(&h, BBC_HOST_UNKNOWN, BBC_MODEL_B, BBC_OVERCLOCK_8X,
                                     BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                     BBC_STATUSBAR_OFF, &latch, &out) ==
          BBC_COST_DROPPED_OVERCLOCK);
    CHECK(out == BBC_OVERCLOCK_4X);
    CHECK(bbc_cost_resolve_overclock(&h, BBC_HOST_UNKNOWN, BBC_MODEL_B, BBC_OVERCLOCK_8X,
                                     BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                     BBC_STATUSBAR_OFF, &latch, &out) == 0u);
    CHECK(bbc_cost_resolve_overclock(&h, BBC_HOST_UNKNOWN, BBC_MODEL_B, BBC_OVERCLOCK_4X,
                                     BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                     BBC_STATUSBAR_OFF, &latch, &out) == 0u);
    CHECK(bbc_cost_resolve_overclock(&h, BBC_HOST_UNKNOWN, BBC_MODEL_B, BBC_OVERCLOCK_8X,
                                     BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                     BBC_STATUSBAR_OFF, &latch, &out) ==
          BBC_COST_DROPPED_OVERCLOCK);

    /* On any board a rate that fails is followed only by failures. */
    CHECK(strcmp(bbc_cost_overclock_needs(BBC_MODEL_B, BBC_OVERCLOCK_OFF, BBC_PICTURE_4_3,
                                          BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF),
                 "any board") == 0);
    for (unsigned f = BBC_HOST_ZERO2W; f < BBC_HOST_FAMILIES; f++) {
        bbc_host_t b;
        int failed = 0;

        bbc_host_make(&b, (bbc_host_family_t)f, 0);
        for (unsigned r = BBC_OVERCLOCK_2X; r <= BBC_OVERCLOCK_8X; r++) {
            int ok = bbc_cost_overclock_fits(&b, BBC_MODEL_B, (bbc_overclock_t)r, BBC_PICTURE_4_3,
                                             BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF);

            CHECK(ok == 0 || failed == 0);
            failed |= !ok;
        }
    }
}

static void test_machines(void)
{
    bbc_host_t h;

    /* The Electron's base and overclock cost less than a BBC's; the three
     * BBC models share a row. */
    CHECK(bbc_cost_base_k(BBC_MODEL_ELECTRON) < bbc_cost_base_k(BBC_MODEL_B));
    CHECK(bbc_cost_base_k(BBC_MODEL_MASTER128) == bbc_cost_base_k(BBC_MODEL_BPLUS));
    CHECK(bbc_cost_overclock_k(BBC_MODEL_ELECTRON, BBC_OVERCLOCK_4X) <
          bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_4X));
    CHECK(bbc_cost_overclock_k(BBC_MODEL_MASTER128, BBC_OVERCLOCK_8X) ==
          bbc_cost_overclock_k(BBC_MODEL_B, BBC_OVERCLOCK_8X));

    /* The Zero 2 W figure is extrapolated: the Electron fits 2x there, a BBC does not. */
    {
        bbc_host_t z;

        bbc_host_make(&z, BBC_HOST_ZERO2W, 0);
        CHECK(bbc_cost_overclock_fits(&z, BBC_MODEL_ELECTRON, BBC_OVERCLOCK_2X, BBC_PICTURE_4_3,
                                      BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF));
        CHECK(!bbc_cost_overclock_fits(&z, BBC_MODEL_B, BBC_OVERCLOCK_2X, BBC_PICTURE_4_3,
                                       BBC_DISPLAY_GENERIC, BBC_STATUSBAR_OFF));
    }
    /* A Pi 3B+ holds a BBC at 2x at 4:3 (measured 12.4 ms) but not at stretch
     * or whole, and not at 4x or 8x. */
    bbc_host_make(&h, BBC_HOST_PI3, 0);
    for (unsigned m = BBC_MODEL_MASTER128; m <= BBC_MODEL_BPLUS; m++) {
        CHECK(bbc_cost_overclock_effective(&h, (bbc_model_t)m, BBC_OVERCLOCK_2X, BBC_PICTURE_4_3,
                                           BBC_DISPLAY_RGB_STRONG, BBC_STATUSBAR_OFF) ==
              BBC_OVERCLOCK_2X);
        CHECK(bbc_cost_overclock_effective(&h, (bbc_model_t)m, BBC_OVERCLOCK_2X,
                                           BBC_PICTURE_STRETCH, BBC_DISPLAY_RGB_STRONG,
                                           BBC_STATUSBAR_OFF) == BBC_OVERCLOCK_OFF);
        CHECK(bbc_cost_overclock_effective(&h, (bbc_model_t)m, BBC_OVERCLOCK_2X, BBC_PICTURE_WHOLE,
                                           BBC_DISPLAY_RGB_STRONG, BBC_STATUSBAR_OFF) ==
              BBC_OVERCLOCK_OFF);
        CHECK(bbc_cost_overclock_effective(&h, (bbc_model_t)m, BBC_OVERCLOCK_8X, BBC_PICTURE_4_3,
                                           BBC_DISPLAY_RGB_STRONG, BBC_STATUSBAR_OFF) ==
              BBC_OVERCLOCK_2X);
    }
    /* A Pi 3B+ holds the Electron at 4x but not a BBC. */
    bbc_host_make(&h, BBC_HOST_PI3, 0);
    CHECK(bbc_cost_overclock_fits(&h, BBC_MODEL_ELECTRON, BBC_OVERCLOCK_4X,
                                  BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                  BBC_STATUSBAR_OFF));
    CHECK(!bbc_cost_overclock_fits(&h, BBC_MODEL_B, BBC_OVERCLOCK_4X,
                                   BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                   BBC_STATUSBAR_OFF));
    CHECK(strcmp(bbc_cost_overclock_needs(BBC_MODEL_ELECTRON, BBC_OVERCLOCK_4X,
                                          BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                          BBC_STATUSBAR_OFF),
                 "a Pi 3 or later") == 0);
    CHECK(strcmp(bbc_cost_overclock_needs(BBC_MODEL_B, BBC_OVERCLOCK_4X,
                                          BBC_PICTURE_4_3, BBC_DISPLAY_GENERIC,
                                          BBC_STATUSBAR_OFF),
                 "a Pi 4 or later") == 0);
}

int main(void)
{
    test_free_options();
    test_each_family();
    test_combinations();
    test_effective();
    test_statusbar();
    test_resolve();
    test_needs();
    test_overclock();
    test_machines();
    if (failures == 0) {
        printf("cost tests passed\n");
        return 0;
    }
    return 1;
}
