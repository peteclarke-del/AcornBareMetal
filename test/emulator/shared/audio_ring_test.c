#include "audio_ring.h"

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

static audio_ring_t ring;

static void test_order_and_partial_take(void)
{
    int16_t out[8];

    audio_ring_clear(&ring);
    for (int16_t i = 1; i <= 5; i++)
    {
        audio_ring_push(&ring, i);
    }
    CHECK(audio_ring_take(&ring, out, 3) == 3);
    CHECK(out[0] == 1 && out[1] == 2 && out[2] == 3);
    /* The rest stays for the next take, oldest first. */
    CHECK(audio_ring_take(&ring, out, 8) == 2);
    CHECK(out[0] == 4 && out[1] == 5);
    CHECK(audio_ring_take(&ring, out, 8) == 0);
}

static void test_overflow_keeps_newest(void)
{
    static int16_t out[AUDIO_RING_SIZE + 4];
    size_t n;

    audio_ring_clear(&ring);
    for (unsigned i = 0; i < AUDIO_RING_SIZE + 10; i++)
    {
        audio_ring_push(&ring, (int16_t)i);
    }
    n = audio_ring_take(&ring, out, sizeof(out) / sizeof(out[0]));
    CHECK(n == AUDIO_RING_SIZE);
    CHECK(out[0] == 10);
    CHECK(out[AUDIO_RING_SIZE - 1] == (int16_t)(AUDIO_RING_SIZE + 9));
}

static void test_wrap_after_take(void)
{
    int16_t out[4];

    audio_ring_clear(&ring);
    for (unsigned round = 0; round < 3; round++)
    {
        for (unsigned i = 0; i < AUDIO_RING_SIZE - 2; i++)
        {
            audio_ring_push(&ring, (int16_t)i);
        }
        while (audio_ring_take(&ring, out, 4) != 0)
        {
        }
    }
    audio_ring_push(&ring, 7);
    audio_ring_push(&ring, 8);
    CHECK(audio_ring_take(&ring, out, 4) == 2);
    CHECK(out[0] == 7 && out[1] == 8);
}

int main(void)
{
    test_order_and_partial_take();
    test_overflow_keeps_newest();
    test_wrap_after_take();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("audio ring tests passed\n");
    return 0;
}
