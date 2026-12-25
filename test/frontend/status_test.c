#include "bbc_status.h"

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

static const bbc_status_live_t live0 = {1, 100, 500, 0, 0, 0, 0, 0};

static void test_hold(void)
{
    bbc_status_t s;
    acorn_status_t m;

    bbc_status_init(&s);
    memset(&m, 0, sizeof m);
    m.has = ACORN_STATUS_HAS_DRIVE0 | (ACORN_STATUS_HAS_DRIVE0 << 1);
    m.drive[0].loaded = 1;
    m.drive[0].io_count = 40;
    /* The first reading only learns the count. */
    CHECK(bbc_status_update(&s, &m, &live0, 1000) == 1);
    CHECK(s.view.drive[0].rw == BBC_STATUS_IDLE);
    CHECK(bbc_status_update(&s, &m, &live0, 2000) == 0);

    m.drive[0].io_count = 41;
    m.drive[0].io_write = 0;
    CHECK(bbc_status_update(&s, &m, &live0, 10000) == 1);
    CHECK(s.view.drive[0].rw == BBC_STATUS_READ);
    CHECK(s.view.drive[1].rw == BBC_STATUS_IDLE);
    /* Still lit inside the hold, with no change to redraw. */
    CHECK(bbc_status_update(&s, &m, &live0, 10000 + BBC_STATUS_HOLD_US - 1) ==
          0);
    CHECK(s.view.drive[0].rw == BBC_STATUS_READ);
    /* A further transfer restarts the hold. */
    m.drive[0].io_count = 42;
    CHECK(bbc_status_update(&s, &m, &live0, 10000 + BBC_STATUS_HOLD_US) == 0);
    CHECK(bbc_status_update(&s, &m, &live0, 10000 + 2 * BBC_STATUS_HOLD_US -
                                                 1) == 0);
    CHECK(s.view.drive[0].rw == BBC_STATUS_READ);
    CHECK(bbc_status_update(&s, &m, &live0, 10000 + 2 * BBC_STATUS_HOLD_US) ==
          1);
    CHECK(s.view.drive[0].rw == BBC_STATUS_IDLE);

    m.drive[0].io_count = 43;
    m.drive[0].io_write = 1;
    CHECK(bbc_status_update(&s, &m, &live0, 900000) == 1);
    CHECK(s.view.drive[0].rw == BBC_STATUS_WRITE);
    /* A count that restarts from zero is activity too. */
    m.drive[0].io_count = 0;
    m.drive[0].io_write = 0;
    CHECK(bbc_status_update(&s, &m, &live0, 1900000) == 1);
    CHECK(s.view.drive[0].rw == BBC_STATUS_READ);
}

static void test_fields(void)
{
    bbc_status_t s;
    acorn_status_t m;
    bbc_status_live_t live = live0;

    bbc_status_init(&s);
    memset(&m, 0, sizeof m);
    m.has = ACORN_STATUS_HAS_CAPS | ACORN_STATUS_HAS_TAPE;
    m.tape_pos_x10 = ACORN_STATUS_TAPE_NONE;
    (void)bbc_status_update(&s, &m, &live, 0);
    CHECK(s.view.caps == 0 && s.view.tape_motor == 0);
    m.caps = 1;
    CHECK(bbc_status_update(&s, &m, &live, 100) == 1);
    CHECK(s.view.caps == 1);
    m.shift = 1;
    CHECK(bbc_status_update(&s, &m, &live, 200) == 1);
    CHECK(s.view.shift == 1);
    m.tape_motor = 1;
    m.tape_pos_x10 = 455;
    CHECK(bbc_status_update(&s, &m, &live, 300) == 1);
    CHECK(s.view.tape_motor == 1 && s.view.tape_pos_x10 == 455);
    m.drive[2].track = 17;
    CHECK(bbc_status_update(&s, &m, &live, 400) == 1);
    CHECK(s.view.drive[2].track == 17);
    live.speed_pct = 90;
    CHECK(bbc_status_update(&s, &m, &live, 500) == 1);
    CHECK(s.view.live.speed_pct == 90);
    live.viewer = 1;
    CHECK(bbc_status_update(&s, &m, &live, 600) == 1);
    CHECK(bbc_status_update(&s, &m, &live, 700) == 0);
}

static void test_busy(void)
{
    bbc_status_t s;
    acorn_status_t m;

    bbc_status_init(&s);
    memset(&m, 0, sizeof m);
    (void)bbc_status_update(&s, &m, &live0, 5000);
    CHECK(bbc_status_busy(&s, 5000, BBC_STATUS_LINGER_US) == 0);
    m.mmc_io_count = 1;
    m.mmc_write = 1;
    (void)bbc_status_update(&s, &m, &live0, 6000);
    CHECK(s.view.mmc == BBC_STATUS_WRITE);
    CHECK(bbc_status_busy(&s, 6000, BBC_STATUS_LINGER_US) == 1);
    CHECK(bbc_status_busy(&s, 6000 + BBC_STATUS_LINGER_US,
                          BBC_STATUS_LINGER_US) == 1);
    CHECK(bbc_status_busy(&s, 6001 + BBC_STATUS_LINGER_US,
                          BBC_STATUS_LINGER_US) == 0);
    /* The tape motor keeps the bar up while it turns. */
    m.tape_motor = 1;
    (void)bbc_status_update(&s, &m, &live0, 9000000);
    CHECK(bbc_status_busy(&s, 9000000, BBC_STATUS_LINGER_US) == 1);
}

int main(void)
{
    test_hold();
    test_fields();
    test_busy();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("status tests passed\n");
    return 0;
}
