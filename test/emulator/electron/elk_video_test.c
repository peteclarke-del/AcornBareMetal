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

int main(void)
{
    test_palette_split();
    test_palette_at_line_start();
    test_mode_split();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("elk video tests passed\n");
    return 0;
}
