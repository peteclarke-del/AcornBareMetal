#include "bbc_speed.h"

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

int main(void)
{
    bbc_fastfwd_t mode = BBC_FASTFWD_OFF;

    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_OFF, 100) == 1u);
    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_2X, 1000) == 2u);
    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_4X, 1000) == 4u);
    /* A fixed rate the host cannot keep up with is cut back. */
    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_4X, 6000) == 2u);
    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_4X, 12000) == 1u);
    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_2X, 40000) == 1u);
    /* Unlimited fills the budget and stops at the cap. */
    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_UNLIMITED, 1000) == 17u);
    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_UNLIMITED, 17000) == 1u);
    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_UNLIMITED, 1) ==
          BBC_FASTFWD_MAX_FIELDS);
    CHECK(bbc_fastfwd_fields(BBC_FASTFWD_UNLIMITED, 0) ==
          BBC_FASTFWD_MAX_FIELDS);
    CHECK(bbc_fastfwd_fields((bbc_fastfwd_t)9, 1000) == 1u);

    {
        bbc_overclock_t rate = BBC_OVERCLOCK_OFF;

        CHECK(bbc_overclock_ratio(BBC_OVERCLOCK_OFF) == 1u);
        CHECK(bbc_overclock_ratio(BBC_OVERCLOCK_2X) == 2u);
        CHECK(bbc_overclock_ratio(BBC_OVERCLOCK_8X) == 8u);
        CHECK(bbc_overclock_ratio(BBC_OVERCLOCK_MAX) == 8u);
        CHECK(bbc_overclock_ratio(BBC_OVERCLOCK_16X) == 16u);
        CHECK(bbc_overclock_ratio(BBC_OVERCLOCK_32X) == 32u);
        CHECK(bbc_overclock_ratio(BBC_OVERCLOCK_64X) == 64u);
        CHECK(strcmp(bbc_overclock_name(BBC_OVERCLOCK_64X), "64x") == 0);
        CHECK(bbc_overclock_parse("16x", &rate) == 0 &&
              rate == BBC_OVERCLOCK_16X);
        CHECK(bbc_overclock_parse("64x", &rate) == 0 &&
              rate == BBC_OVERCLOCK_64X);
        for (int i = 0; i < BBC_OVERCLOCK_COUNT; i++)
        {
            CHECK(bbc_overclock_parse(bbc_overclock_name((bbc_overclock_t)i),
                                      &rate) == 0);
            CHECK((int)rate == i);
        }
        CHECK(bbc_overclock_parse("128x", &rate) == -1);
        CHECK(bbc_overclock_parse(NULL, &rate) == -1);
    }
    {
        bbc_governor_t g;
        unsigned r;

        /* A light load climbs a step a window to the ceiling and stops. */
        bbc_governor_init(&g);
        for (int w = 0; w < 10; w++)
        {
            for (unsigned i = 0; i < BBC_MAX_WINDOW; i++)
            {
                r = bbc_governor_field(&g, 3000u, 16u);
            }
        }
        CHECK(r == 16u);
        /* Over the target it halves and waits before trying again. */
        for (unsigned i = 0; i < BBC_MAX_WINDOW; i++)
        {
            r = bbc_governor_field(&g, 18000u, 16u);
        }
        CHECK(r == 8u);
        for (int w = 0; w < (int)BBC_MAX_HOLD_WINDOWS; w++)
        {
            for (unsigned i = 0; i < BBC_MAX_WINDOW; i++)
            {
                r = bbc_governor_field(&g, 3000u, 16u);
            }
        }
        CHECK(r == 8u);
        for (unsigned i = 0; i < BBC_MAX_WINDOW; i++)
        {
            r = bbc_governor_field(&g, 3000u, 16u);
        }
        CHECK(r == 16u);
        /* A load in the middle band holds the rate. */
        for (unsigned i = 0; i < BBC_MAX_WINDOW; i++)
        {
            r = bbc_governor_field(&g, 12000u, 32u);
        }
        CHECK(r == 16u);
        /* It never falls under 2x and a lower ceiling pulls it down. */
        bbc_governor_init(&g);
        for (unsigned i = 0; i < BBC_MAX_WINDOW; i++)
        {
            r = bbc_governor_field(&g, 19000u, 16u);
        }
        CHECK(r == 2u);
        g.ratio = 16u;
        CHECK(bbc_governor_field(&g, 1000u, 4u) == 4u);
    }
    for (int i = 0; i < BBC_FASTFWD_COUNT; i++)
    {
        CHECK(bbc_fastfwd_parse(bbc_fastfwd_name((bbc_fastfwd_t)i), &mode) == 0);
        CHECK((int)mode == i);
    }
    CHECK(bbc_fastfwd_parse("3x", &mode) == -1);
    CHECK(bbc_fastfwd_parse(NULL, &mode) == -1);
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("speed tests passed\n");
    return 0;
}
