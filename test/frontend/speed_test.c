#include "bbc_speed.h"

#include <stdio.h>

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
