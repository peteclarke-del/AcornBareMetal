#include "../../../src/emulator/bbc/bbc_machine.c"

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

#define KEY_A 0x41
#define KEY_B 0x65

static int down(const bbc_machine_t *m, int ikn)
{
    return m->key_matrix[(ikn >> 4) & 7][ikn & 15];
}

static void run(bbc_machine_t *m, uint64_t n)
{
    while (n-- != 0)
    {
        machine_tick(m);
    }
}

static void test_hold_and_order(void)
{
    bbc_machine_t *m = bbc_machine_create();

    bbc_machine_key(m, KEY_A, 1);
    bbc_machine_key(m, KEY_A, 0);
    bbc_machine_key(m, KEY_B, 1);
    CHECK(bbc_machine_keys_pending(m) == 1);
    CHECK(down(m, KEY_A) == 0);
    run(m, 10);
    CHECK(down(m, KEY_A) == 1);
    CHECK(down(m, KEY_B) == 0);
    /* The release waits out the minimum hold, and B keeps its place behind. */
    run(m, BBC_KEY_MIN_HOLD - 100u);
    CHECK(down(m, KEY_A) == 1);
    run(m, 200);
    CHECK(down(m, KEY_A) == 0);
    CHECK(down(m, KEY_B) == 1);
    CHECK(bbc_machine_keys_pending(m) == 0);
    bbc_machine_destroy(m);
}

static void test_full_and_wrap(void)
{
    bbc_machine_t *m = bbc_machine_create();
    int round;
    int i;
    size_t size = sizeof(m->key_events) / sizeof(m->key_events[0]);
    size_t held;

    for (i = 0; i < (int)size + 100; i++)
    {
        bbc_machine_key(m, KEY_A, i & 1 ? 0 : 1);
    }
    held = (m->key_tail + size - m->key_head) % size;
    CHECK(held == size - 1u);
    CHECK(bbc_machine_keys_pending(m) == 1);
    /* Drain and refill several times so the ring indices wrap. */
    for (round = 0; round < 3; round++)
    {
        m->cycles += (uint64_t)size * BBC_KEY_MIN_HOLD + 10u;
        run(m, 10);
        CHECK(bbc_machine_keys_pending(m) == 0);
        CHECK(down(m, KEY_A) == 1); /* the last event kept is a press */
        for (i = 0; i < 50; i++)
        {
            bbc_machine_key(m, KEY_B, 1);
            bbc_machine_key(m, KEY_B, 0);
        }
        CHECK(bbc_machine_keys_pending(m) == 1);
    }
    bbc_machine_destroy(m);
}

int main(void)
{
    test_hold_and_order();
    test_full_and_wrap();
    if (failures != 0)
    {
        printf("keyq bbc test: %d failure(s)\n", failures);
        return 1;
    }
    printf("keyq bbc test: ok\n");
    return 0;
}
