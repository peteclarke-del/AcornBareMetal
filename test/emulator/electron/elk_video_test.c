#include "../../../src/emulator/electron/elk_machine.c"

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

#define FIELD_TICKS (ELK_FIELD_LINES * ELK_LINE_TICKS)

static void palette_all(elk_machine_t *m, uint8_t value)
{
    for (unsigned reg = 8; reg < 16; reg++)
    {
        mem_write(m, (uint16_t)(0xFE00u + reg), value);
    }
}

/* A MODE 0 screen of set bits at &3000, then one field to start the beam at
 * the top of a field with the counters in step. */
static elk_machine_t *setup(void)
{
    elk_machine_t *m = elk_machine_create();

    memset(m->ram + 0x3000, 0xFF, 0x5000);
    mem_write(m, 0xFE07, 0x00);
    mem_write(m, 0xFE02, 0x00);
    mem_write(m, 0xFE03, 0x18);
    palette_all(m, 0x00);
    advance(m, FIELD_TICKS);
    return m;
}

static void run_to(elk_machine_t *m, unsigned line, unsigned lt)
{
    while (m->line != line || m->lt != lt)
    {
        advance(m, 1);
    }
}

/* All eight palette registers change in the middle of line 10, at tick 40.
 * Ticks 0 to 39 have drawn 40 bytes of eight pixels, so pixels 0 to 319 keep
 * the old colours and the rest of the line and every later line take the new
 * ones. */
static void test_palette_split(void)
{
    elk_machine_t *m = setup();
    uint8_t before;
    uint8_t after;

    run_to(m, 10, 40);
    palette_all(m, 0x7F);
    advance(m, FIELD_TICKS - (10u * ELK_LINE_TICKS + 40u) + ELK_LINE_TICKS);
    before = m->plane[9][0];
    after = m->plane[11][0];
    CHECK(before != after);
    CHECK(m->plane[9][639] == before);
    CHECK(m->plane[10][0] == before);
    CHECK(m->plane[10][319] == before);
    CHECK(m->plane[10][320] == after);
    CHECK(m->plane[10][639] == after);
    CHECK(m->plane[255][639] == after);
    free(m);
}

/* A change at the very start of a line shows from its first pixel. */
static void test_palette_at_line_start(void)
{
    elk_machine_t *m = setup();
    uint8_t before;

    run_to(m, 20, 0);
    before = m->plane[19][0];
    palette_all(m, 0x7F);
    advance(m, 2u * ELK_LINE_TICKS);
    CHECK(m->plane[19][639] == before);
    CHECK(m->plane[20][0] != before);
    free(m);
}

/* A mode change in the middle of a line: from MODE 0 to MODE 4, bytes then
 * span 16 pixels, so the change lands on a 16 pixel boundary. */
static void test_mode_split(void)
{
    elk_machine_t *m = setup();

    run_to(m, 30, 41);
    mem_write(m, 0xFE07, 4u << 3);
    advance(m, 2u * ELK_LINE_TICKS);
    /* 41 ticks drew 328 pixels; the new mode resumes on the next 16 pixel
     * boundary and still draws to the end of the line. */
    CHECK(m->plane[30][0] == m->plane[29][0]);
    CHECK(m->plane[30][327] == m->plane[29][327]);
    CHECK(m->plane[30][335] == m->plane[29][335]);
    CHECK(m->plane[30][639] == m->plane[29][639]);
    free(m);
}

/* The display end interrupt follows the mode in force when its tick comes:
 * MODE 0 ends after 256 lines, MODE 3 after 250. */
static void test_display_end_follows_mode(void)
{
    elk_machine_t *m = setup();

    mem_write(m, 0xFE07, 3u << 3);
    m->ula.status = 0;
    run_to(m, 249, DISPLAY_END_TICK - 1u);
    CHECK((m->ula.status & ELK_INT_DISPLAY_END) == 0u);
    advance(m, 1);
    CHECK((m->ula.status & ELK_INT_DISPLAY_END) != 0u);
    free(m);

    m = setup();
    m->ula.status = 0;
    run_to(m, 100, 0);
    mem_write(m, 0xFE07, 3u << 3);
    run_to(m, 249, DISPLAY_END_TICK - 1u);
    advance(m, 1);
    CHECK((m->ula.status & ELK_INT_DISPLAY_END) != 0u);
    free(m);

    m = setup();
    m->ula.status = 0;
    run_to(m, 255, DISPLAY_END_TICK - 1u);
    CHECK((m->ula.status & ELK_INT_DISPLAY_END) == 0u);
    advance(m, 1);
    CHECK((m->ula.status & ELK_INT_DISPLAY_END) != 0u);
    free(m);
}

/* The real time clock interrupt comes at the start of line 100. */
static void test_rtc_line(void)
{
    elk_machine_t *m = setup();

    m->ula.status = 0;
    run_to(m, 99, ELK_LINE_TICKS - 1u);
    CHECK((m->ula.status & ELK_INT_RTC) == 0u);
    advance(m, 1);
    CHECK((m->ula.status & ELK_INT_RTC) != 0u);
    free(m);
}

/* A screen start written in the middle of a field applies from the next
 * field; the address counter of the one being drawn is not disturbed. */
static void test_start_latched_at_field_start(void)
{
    elk_machine_t *m = setup();
    uint16_t addr;

    run_to(m, 50, 10);
    addr = m->ula.addr;
    mem_write(m, 0xFE02, 0x80);
    mem_write(m, 0xFE03, 0x10);
    CHECK(m->ula.addr == addr);
    run_to(m, 0, 1);
    CHECK(m->ula.addr == m->ula.start);
    free(m);
}

/* The CPU's cost for a RAM cycle follows the live mode and beam position: the
 * same cycle waits for the fetch in MODE 0 and does not in MODE 4 once the
 * mode register has been written. */
static void test_contention_follows_mode(void)
{
    elk_machine_t *m = setup();
    unsigned slow;
    unsigned fast;

    run_to(m, 10, 20);
    slow = elk_cycle_ticks(m->ula.mode, m->line, m->lt, ELK_CLASS_RAM);
    mem_write(m, 0xFE07, 4u << 3);
    fast = elk_cycle_ticks(m->ula.mode, m->line, m->lt, ELK_CLASS_RAM);
    CHECK(slow > fast);
    CHECK(slow == ELK_FETCH_TICKS - m->lt + 2u);
    free(m);
}

int main(void)
{
    test_palette_split();
    test_palette_at_line_start();
    test_mode_split();
    test_display_end_follows_mode();
    test_rtc_line();
    test_start_latched_at_field_start();
    test_contention_follows_mode();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("elk video tests passed\n");
    return 0;
}
