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

static int fits(bbc_host_family_t f, bbc_picture_t p, bbc_scanlines_t s)
{
    bbc_host_t h;

    bbc_host_make(&h, f, 0);
    return bbc_cost_fits(&h, p, s);
}

static void test_free_options(void)
{
    /* Nothing that costs nothing is ever held back, even on a board whose
     * budget is under the base cost. */
    for (unsigned f = 0; f < BBC_HOST_FAMILIES; f++) {
        CHECK(fits((bbc_host_family_t)f, BBC_PICTURE_4_3, BBC_SCANLINES_OFF));
    }
    CHECK(bbc_cost_picture_k(BBC_PICTURE_4_3) == 0u);
    CHECK(bbc_cost_scanlines_k(BBC_SCANLINES_OFF) == 0u);
}

static void test_each_family(void)
{
    /* Stretch and whole numbers need a Pi 4. */
    for (unsigned p = BBC_PICTURE_STRETCH; p < BBC_PICTURE_COUNT; p++) {
        CHECK(!fits(BBC_HOST_UNKNOWN, (bbc_picture_t)p, BBC_SCANLINES_OFF));
        CHECK(!fits(BBC_HOST_ZERO2W, (bbc_picture_t)p, BBC_SCANLINES_OFF));
        CHECK(!fits(BBC_HOST_PI3, (bbc_picture_t)p, BBC_SCANLINES_OFF));
        CHECK(fits(BBC_HOST_PI4, (bbc_picture_t)p, BBC_SCANLINES_OFF));
        CHECK(fits(BBC_HOST_PI5, (bbc_picture_t)p, BBC_SCANLINES_OFF));
    }
    /* Scanlines fit a Pi 3 and up, not a Zero 2 W or an unknown board. */
    for (unsigned s = BBC_SCANLINES_LIGHT; s < BBC_SCANLINES_COUNT; s++) {
        CHECK(!fits(BBC_HOST_UNKNOWN, BBC_PICTURE_4_3, (bbc_scanlines_t)s));
        CHECK(!fits(BBC_HOST_ZERO2W, BBC_PICTURE_4_3, (bbc_scanlines_t)s));
        CHECK(fits(BBC_HOST_PI3, BBC_PICTURE_4_3, (bbc_scanlines_t)s));
        CHECK(fits(BBC_HOST_PI4, BBC_PICTURE_4_3, (bbc_scanlines_t)s));
        CHECK(fits(BBC_HOST_PI5, BBC_PICTURE_4_3, (bbc_scanlines_t)s));
    }
}

static void test_combinations(void)
{
    /* The worst combination still fits a Pi 4 and a Pi 5. */
    CHECK(bbc_cost_options_k(BBC_PICTURE_STRETCH, BBC_SCANLINES_STRONG) >
          bbc_cost_picture_k(BBC_PICTURE_STRETCH));
    for (unsigned p = 0; p < BBC_PICTURE_COUNT; p++) {
        for (unsigned s = 0; s < BBC_SCANLINES_COUNT; s++) {
            CHECK(fits(BBC_HOST_PI4, (bbc_picture_t)p, (bbc_scanlines_t)s));
            CHECK(fits(BBC_HOST_PI5, (bbc_picture_t)p, (bbc_scanlines_t)s));
        }
    }
    /* On a Pi 3 whole and stretch drop first, and scanlines are then
     * judged on their own. */
    {
        bbc_host_t h;
        bbc_picture_t p;
        bbc_scanlines_t s;

        bbc_host_make(&h, BBC_HOST_PI3, 0);
        bbc_cost_effective(&h, BBC_PICTURE_STRETCH, BBC_SCANLINES_STRONG,
                           &p, &s);
        CHECK(p == BBC_PICTURE_4_3 && s == BBC_SCANLINES_STRONG);
    }
}

static void test_effective(void)
{
    bbc_host_t h;
    bbc_picture_t p;
    bbc_scanlines_t s;

    bbc_host_make(&h, BBC_HOST_ZERO2W, 0);
    bbc_cost_effective(&h, BBC_PICTURE_WHOLE, BBC_SCANLINES_LIGHT, &p, &s);
    CHECK(p == BBC_PICTURE_4_3 && s == BBC_SCANLINES_OFF);
    bbc_cost_effective(&h, BBC_PICTURE_4_3, BBC_SCANLINES_OFF, &p, &s);
    CHECK(p == BBC_PICTURE_4_3 && s == BBC_SCANLINES_OFF);
    bbc_host_make(&h, BBC_HOST_PI4, 0);
    bbc_cost_effective(&h, BBC_PICTURE_STRETCH, BBC_SCANLINES_STRONG, &p, &s);
    CHECK(p == BBC_PICTURE_STRETCH && s == BBC_SCANLINES_STRONG);
    /* A throttled Pi 4 can lose what it held at full clock. */
    bbc_host_make(&h, BBC_HOST_PI4, 700);
    bbc_cost_effective(&h, BBC_PICTURE_STRETCH, BBC_SCANLINES_OFF, &p, &s);
    CHECK(p == BBC_PICTURE_4_3);
}

static void test_needs(void)
{
    CHECK(strcmp(bbc_cost_needs(BBC_PICTURE_4_3, BBC_SCANLINES_OFF),
                 "any board") == 0);
    CHECK(strcmp(bbc_cost_needs(BBC_PICTURE_STRETCH, BBC_SCANLINES_OFF),
                 "a Pi 4 or later") == 0);
    CHECK(strcmp(bbc_cost_needs(BBC_PICTURE_4_3, BBC_SCANLINES_LIGHT),
                 "a Pi 3 or later") == 0);
    CHECK(strcmp(bbc_cost_needs(BBC_PICTURE_STRETCH, BBC_SCANLINES_STRONG),
                 "a Pi 4 or later") == 0);
}

int main(void)
{
    test_free_options();
    test_each_family();
    test_combinations();
    test_effective();
    test_needs();
    if (failures == 0) {
        printf("cost tests passed\n");
        return 0;
    }
    return 1;
}
