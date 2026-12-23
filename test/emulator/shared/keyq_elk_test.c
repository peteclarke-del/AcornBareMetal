#include "../../../src/emulator/electron/elk_machine.c"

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

#define KEY_A (4 * 12 + 2)
#define KEY_B (4 * 6 + 1)

static int down(const elk_machine_t *m, int key)
{
    return (m->keys[(unsigned)key >> 2] >> (key & 3)) & 1;
}

/* Events are delivered at the end of each scan line. */
static void run(elk_machine_t *m, uint64_t n)
{
    m->cycles += n;
    process_keys(m);
}

static void test_hold_and_order(void)
{
    elk_machine_t *m = elk_machine_create();

    elk_machine_key(m, KEY_A, 1);
    elk_machine_key(m, KEY_A, 0);
    elk_machine_key(m, KEY_B, 1);
    CHECK(elk_machine_keys_pending(m) == 1);
    run(m, 10);
    CHECK(down(m, KEY_A) == 1);
    CHECK(down(m, KEY_B) == 0);
    run(m, KEY_HOLD - 100u);
    CHECK(down(m, KEY_A) == 1);
    run(m, 200);
    CHECK(down(m, KEY_A) == 0);
    CHECK(down(m, KEY_B) == 1);
    CHECK(elk_machine_keys_pending(m) == 0);
    elk_machine_destroy(m);
}

static void test_full_and_wrap(void)
{
    elk_machine_t *m = elk_machine_create();
    int round;
    int i;

    for (i = 0; i < KEY_EVENTS + 100; i++)
    {
        elk_machine_key(m, KEY_A, i & 1 ? 0 : 1);
    }
    CHECK(m->keyq.tail - m->keyq.head == KEY_EVENTS);
    for (round = 0; round < 3; round++)
    {
        run(m, (uint64_t)KEY_EVENTS * KEY_HOLD + 10u);
        CHECK(elk_machine_keys_pending(m) == 0);
        CHECK(down(m, KEY_A) == 0);
        for (i = 0; i < 50; i++)
        {
            elk_machine_key(m, KEY_B, 1);
            elk_machine_key(m, KEY_B, 0);
        }
        CHECK(elk_machine_keys_pending(m) == 1);
    }
    elk_machine_destroy(m);
}

int main(void)
{
    test_hold_and_order();
    test_full_and_wrap();
    if (failures != 0)
    {
        printf("keyq elk test: %d failure(s)\n", failures);
        return 1;
    }
    printf("keyq elk test: ok\n");
    return 0;
}
