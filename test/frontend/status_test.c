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

static const bbc_status_live_t live0 = {1, 100, 500, 0, 0, 0, 0, 0, 0, 0, 1, 0, {0, 0}};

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

static void row(const bbc_status_cells_t *c, char *out)
{
    memcpy(out, c->ch, BBC_STATUS_COLS);
    out[BBC_STATUS_COLS] = '\0';
}

static int starts(const char *row_text, const char *prefix)
{
    return strncmp(row_text, prefix, strlen(prefix)) == 0;
}

static int ends(const char *row_text, const char *suffix)
{
    size_t n = strlen(row_text);
    size_t k = strlen(suffix);

    return n >= k && strcmp(row_text + n - k, suffix) == 0;
}

/* B: lock LEDs, two 8271 drives, tape and an SD card. */
static void test_row_bbc(void)
{
    bbc_status_t s;
    acorn_status_t m;
    bbc_status_live_t live = live0;
    bbc_status_cells_t c;
    char t[BBC_STATUS_COLS + 1];

    bbc_status_init(&s);
    memset(&m, 0, sizeof m);
    m.has = ACORN_STATUS_HAS_CAPS | ACORN_STATUS_HAS_SHIFT |
            ACORN_STATUS_HAS_TAPE | ACORN_STATUS_HAS_DRIVE0 |
            (ACORN_STATUS_HAS_DRIVE0 << 1) | ACORN_STATUS_HAS_MMC;
    m.tape_pos_x10 = ACORN_STATUS_TAPE_NONE;
    m.drive[0].loaded = 1;
    m.drive[0].track = 7;
    m.caps = 1;
    (void)bbc_status_update(&s, &m, &live, 100);
    bbc_status_cells(&s.view, &c);
    row(&c, t);
    CHECK(starts(t, "PWR CAPS SHFT D0 T07   D1 --    TAPE -- SD "));
    CHECK(ends(t, "100% 50.0"));
    CHECK(c.attr[0] == BBC_STATUS_ATTR_ON);  /* PWR */
    CHECK(c.attr[4] == BBC_STATUS_ATTR_ON);  /* CAPS */
    CHECK(c.attr[9] == BBC_STATUS_ATTR_DIM); /* SHFT */
    CHECK(c.attr[13] == BBC_STATUS_ATTR_TEXT);
    CHECK(c.attr[14] == BBC_STATUS_ATTR_DIM); /* D0, no motor */

    m.drive[0].motor = 1;
    m.drive[0].io_count = 1;
    m.drive[0].io_write = 1;
    m.tape_motor = 1;
    m.tape_pos_x10 = 456;
    (void)bbc_status_update(&s, &m, &live, 200);
    bbc_status_cells(&s.view, &c);
    row(&c, t);
    CHECK(starts(t, "PWR CAPS SHFT D0 T07 W D1 --    TAPE 45% SD "));
    CHECK(c.attr[14] == BBC_STATUS_ATTR_WRITE);
    CHECK(c.attr[32] == BBC_STATUS_ATTR_ON); /* TAPE */

    live.late = 1;
    live.muted = 1;
    live.viewer = 1;
    live.control = 1;
    live.debugger = 1;
    live.speed_pct = 87;
    live.fps_x10 = 431;
    (void)bbc_status_update(&s, &m, &live, 300);
    bbc_status_cells(&s.view, &c);
    row(&c, t);
    CHECK(ends(t, "87% 43.1 MUTE VNC CTL DBG"));
    CHECK(c.attr[BBC_STATUS_COLS - 1] == BBC_STATUS_ATTR_WARN);
    CHECK(c.attr[BBC_STATUS_COLS - 25] == BBC_STATUS_ATTR_WARN);

    live.throttled = 1;
    (void)bbc_status_update(&s, &m, &live, 400);
    bbc_status_cells(&s.view, &c);
    row(&c, t);
    CHECK(ends(t, "87% 43.1 THR MUTE VNC CTL DBG"));
    CHECK(c.attr[BBC_STATUS_COLS - 20] == BBC_STATUS_ATTR_WARN);
}

/* When the groups cannot both fit, the speed and the debugger hold stay and
 * the lesser remote flags go. */
static void test_row_crowded(void)
{
    bbc_status_t s;
    acorn_status_t m;
    bbc_status_live_t live = live0;
    bbc_status_cells_t c;
    char t[BBC_STATUS_COLS + 1];

    bbc_status_init(&s);
    memset(&m, 0, sizeof m);
    m.has = ACORN_STATUS_HAS_CAPS | ACORN_STATUS_HAS_SHIFT |
            ACORN_STATUS_HAS_TAPE | ACORN_STATUS_HAS_MMC;
    for (int d = 0; d < ACORN_STATUS_DRIVES; d++)
    {
        m.has |= ACORN_STATUS_HAS_DRIVE0 << d;
        m.drive[d].loaded = 1;
    }
    m.tape_pos_x10 = 456;
    live.muted = live.viewer = live.control = live.debugger = 1;
    (void)bbc_status_update(&s, &m, &live, 100);
    bbc_status_cells(&s.view, &c);
    row(&c, t);
    CHECK(strstr(t, "100% 50.0") != NULL);
    CHECK(ends(t, "DBG"));
    CHECK(strstr(t, "VNC") == NULL && strstr(t, "MUTE") == NULL);
    CHECK(strstr(t, "SD") != NULL);
}

/* An Electron with nothing fitted shows no drives, shift light or card. */
static void test_row_electron(void)
{
    bbc_status_t s;
    acorn_status_t m;
    bbc_status_cells_t c;
    bbc_status_live_t live = {1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, {0, 0}};
    char t[BBC_STATUS_COLS + 1];
    bbc_status_cells_t again;

    bbc_status_init(&s);
    memset(&m, 0, sizeof m);
    m.has = ACORN_STATUS_HAS_CAPS | ACORN_STATUS_HAS_TAPE;
    m.tape_pos_x10 = ACORN_STATUS_TAPE_NONE;
    (void)bbc_status_update(&s, &m, &live, 100);
    bbc_status_cells(&s.view, &c);
    row(&c, t);
    CHECK(starts(t, "PWR CAPS TAPE --  "));
    CHECK(strstr(t, "SHFT") == NULL && strstr(t, "D0") == NULL &&
          strstr(t, "SD") == NULL && strstr(t, "%") == NULL);
    bbc_status_cells(&s.view, &again);
    CHECK(bbc_status_cells_equal(&c, &again) == 1);
    m.caps = 1;
    (void)bbc_status_update(&s, &m, &live, 200);
    bbc_status_cells(&s.view, &again);
    CHECK(bbc_status_cells_equal(&c, &again) == 0);
}

/* 50 fields in a second read as 100% and 50.0; a held machine as 0 and a
 * late field turns the flag on for that second only. */
static void test_rate(void)
{
    bbc_status_rate_t r;
    uint64_t now = 1000;
    int changed = 0;

    bbc_status_rate_reset(&r);
    CHECK(bbc_status_rate_field(&r, now, 1, 1, 0) == 0);
    for (int sec = 0; sec < 2; sec++)
    {
        for (int i = 0; i < 50; i++)
        {
            now += 20000;
            changed |= bbc_status_rate_field(&r, now, 1, 1, 0);
        }
    }
    CHECK(changed == 1);
    CHECK(r.speed_pct == 100 && r.fps_x10 == 500 && r.late_last == 0);
    changed = 0;
    for (int i = 0; i < 50; i++)
    {
        now += 20000;
        changed |= bbc_status_rate_field(&r, now, 1, 1, i == 7);
    }
    CHECK(changed == 1 && r.late_last == 1);
    /* A debugger holds the machine: nothing runs, nothing is shown. */
    for (int i = 0; i < 50; i++)
    {
        now += 20000;
        (void)bbc_status_rate_field(&r, now, 0, 0, 0);
    }
    CHECK(r.speed_pct == 0 && r.fps_x10 == 0 && r.late_last == 0);
    /* Running at 80%: 40 fields a second. */
    for (int i = 0; i < 40; i++)
    {
        now += 25000;
        (void)bbc_status_rate_field(&r, now, 1, 1, 0);
    }
    CHECK(r.speed_pct == 80 && r.fps_x10 == 400);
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

static void test_stick_and_warp(void)
{
    joy_stick_t j = {0, 0, 0};

    CHECK(bbc_status_stick(&j) == 0u);
    j.x = 16384;
    j.y = -16384;
    CHECK(bbc_status_stick(&j) == 0u);
    j.x = 20000;
    CHECK(bbc_status_stick(&j) == BBC_STATUS_JOY_RIGHT);
    j.x = -20000;
    j.y = 32767;
    CHECK(bbc_status_stick(&j) ==
          (BBC_STATUS_JOY_LEFT | BBC_STATUS_JOY_DOWN));
    j.x = 0;
    j.y = -20000;
    j.buttons = JOY_FIRE2;
    CHECK(bbc_status_stick(&j) == (BBC_STATUS_JOY_UP | BBC_STATUS_JOY_FIRE));
    CHECK(!bbc_status_warp(100));
    CHECK(!bbc_status_warp(105));
    CHECK(bbc_status_warp(106));
}

/* The new live fields are part of the view, so a change redraws. */
static void test_live_fields_redraw(void)
{
    bbc_status_t s;
    acorn_status_t m;
    bbc_status_live_t l = live0;

    bbc_status_init(&s);
    memset(&m, 0, sizeof m);
    (void)bbc_status_update(&s, &m, &l, 1000);
    CHECK(bbc_status_update(&s, &m, &l, 2000) == 0);
    l.warp = 1;
    CHECK(bbc_status_update(&s, &m, &l, 3000) == 1);
    l.overclock = 4;
    CHECK(bbc_status_update(&s, &m, &l, 4000) == 1);
    l.tube = 1;
    CHECK(bbc_status_update(&s, &m, &l, 5000) == 1);
    l.stick[1] = BBC_STATUS_JOY_FIRE;
    CHECK(bbc_status_update(&s, &m, &l, 6000) == 1);
    CHECK(s.view.live.stick[1] == BBC_STATUS_JOY_FIRE);
    CHECK(bbc_status_update(&s, &m, &l, 7000) == 0);
}

int main(void)
{
    test_hold();
    test_stick_and_warp();
    test_live_fields_redraw();
    test_fields();
    test_busy();
    test_rate();
    test_row_bbc();
    test_row_electron();
    test_row_crowded();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("status tests passed\n");
    return 0;
}
