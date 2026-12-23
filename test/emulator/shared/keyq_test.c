#include "keyq.h"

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

static keyq_t q;

static void test_order_and_due(void)
{
    keyq_event_t e = {0, 0, 0};

    keyq_init(&q, 8);
    CHECK(!keyq_pending(&q));
    CHECK(keyq_push(&q, 100, 5, 1));
    CHECK(keyq_push(&q, 200, 5, 0));
    CHECK(keyq_pending(&q));
    CHECK(!keyq_pop_due(&q, 99, &e));
    CHECK(keyq_pop_due(&q, 100, &e));
    CHECK(e.due == 100 && e.key == 5 && e.down == 1);
    CHECK(!keyq_pop_due(&q, 199, &e));
    CHECK(keyq_pop_due(&q, 1000, &e));
    CHECK(e.due == 200 && e.down == 0);
    CHECK(!keyq_pending(&q));
    CHECK(!keyq_pop_due(&q, 1000, &e));
}

static void test_full_and_wrap(void)
{
    keyq_event_t e = {0, 0, 0};
    unsigned i;
    unsigned round;

    keyq_init(&q, 4);
    for (i = 0; i < 4; i++)
    {
        CHECK(keyq_push(&q, i, (int)i, 1));
    }
    CHECK(!keyq_push(&q, 9, 9, 1));
    for (round = 0; round < 3u * KEYQ_SIZE / 4u; round++)
    {
        CHECK(keyq_pop_due(&q, 100000, &e));
        CHECK(keyq_push(&q, round + 10u, (int)(round & 0x7Fu), 2));
    }
    for (i = 0; i < 4; i++)
    {
        CHECK(keyq_pop_due(&q, 100000, &e));
    }
    CHECK(!keyq_pending(&q));
    CHECK(e.down == 1);
}

int main(void)
{
    test_order_and_due();
    test_full_and_wrap();
    if (failures != 0)
    {
        printf("keyq: %d failures\n", failures);
        return 1;
    }
    printf("keyq: all tests passed\n");
    return 0;
}
