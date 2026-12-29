#include "bbc_pointer.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static void test_origin_and_deltas(void)
{
    bbc_pointer_t p;
    int dx;
    int dy;

    bbc_pointer_init(&p, 640, 512);
    bbc_pointer_event(&p, 0, 300, 200);
    CHECK(bbc_pointer_take(&p, &dx, &dy) == 0 && dx == 0 && dy == 0);
    bbc_pointer_event(&p, 0, 310, 195);
    bbc_pointer_event(&p, 0, 312, 195);
    CHECK(bbc_pointer_take(&p, &dx, &dy) == 0);
    CHECK(dx == 12 * BBC_POINTER_SCALE && dy == -5 * BBC_POINTER_SCALE);
    CHECK(bbc_pointer_take(&p, &dx, &dy) == 0 && dx == 0 && dy == 0);
}

static void test_buttons(void)
{
    bbc_pointer_t p;
    int dx;
    int dy;

    bbc_pointer_init(&p, 640, 512);
    bbc_pointer_event(&p, 1u, 10, 10);
    CHECK(bbc_pointer_take(&p, &dx, &dy) == 1u);
    bbc_pointer_event(&p, 5u | 8u, 10, 10);
    CHECK(bbc_pointer_take(&p, &dx, &dy) == 5u);
    bbc_pointer_reset(&p);
    CHECK(bbc_pointer_take(&p, &dx, &dy) == 0u);
}

static void test_clip_and_rejoin(void)
{
    bbc_pointer_t p;
    int dx;
    int dy;

    bbc_pointer_init(&p, 100, 50);
    bbc_pointer_event(&p, 0, 90, 40);
    bbc_pointer_event(&p, 0, 500, -20);
    bbc_pointer_take(&p, &dx, &dy);
    CHECK(dx == 9 * BBC_POINTER_SCALE && dy == -40 * BBC_POINTER_SCALE);
    bbc_pointer_event(&p, 0, 95, 0);
    bbc_pointer_take(&p, &dx, &dy);
    CHECK(dx == -4 * BBC_POINTER_SCALE && dy == 0);
    bbc_pointer_reset(&p);
    bbc_pointer_event(&p, 0, 10, 10);
    bbc_pointer_take(&p, &dx, &dy);
    CHECK(dx == 0 && dy == 0);
}

static void test_bank_is_capped(void)
{
    bbc_pointer_t p;
    int dx;
    int dy;

    bbc_pointer_init(&p, 640, 512);
    bbc_pointer_event(&p, 0, 0, 0);
    for (int i = 0; i < 100000; i++)
    {
        bbc_pointer_event(&p, 0, i % 2 ? 0 : 639, i % 2 ? 0 : 511);
    }
    bbc_pointer_event(&p, 0, 639, 511);
    (void)bbc_pointer_take(&p, &dx, &dy);
    CHECK(dx >= -BBC_POINTER_BANK && dx <= BBC_POINTER_BANK);
    CHECK(dy >= -BBC_POINTER_BANK && dy <= BBC_POINTER_BANK);
}

int main(void)
{
    test_origin_and_deltas();
    test_buttons();
    test_clip_and_rejoin();
    test_bank_is_capped();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("pointer_test: ok\n");
    return 0;
}
