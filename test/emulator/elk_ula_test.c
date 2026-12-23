#include "elk_ula.h"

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

static uint8_t ram[0x8000];
static uint8_t line[ELK_LINE_PIXELS];

static void test_interrupts(void)
{
    elk_ula_t u;

    elk_ula_reset(&u, 1);
    CHECK((elk_ula_read_status(&u) & ELK_INT_POWER_ON) != 0);
    CHECK((elk_ula_read_status(&u) & ELK_INT_POWER_ON) == 0);
    CHECK(elk_ula_irq(&u) == 0);
    elk_ula_raise(&u, ELK_INT_RTC);
    CHECK(elk_ula_irq(&u) == 0);
    elk_ula_write(&u, 0, ELK_INT_RTC);
    CHECK(elk_ula_irq(&u) == 1);
    CHECK((elk_ula_read_status(&u) & 0x81u) == 0x81u);
    elk_ula_write(&u, 5, 0x20);
    CHECK(elk_ula_irq(&u) == 0);
    elk_ula_raise(&u, ELK_INT_POWER_ON);
    CHECK(elk_ula_irq(&u) == 0);
    elk_ula_write(&u, 0, 0xFF);
    elk_ula_raise(&u, ELK_INT_DISPLAY_END);
    elk_ula_write(&u, 5, 0x10);
    CHECK(elk_ula_irq(&u) == 0);
    elk_ula_raise(&u, ELK_INT_HIGH_TONE);
    elk_ula_write(&u, 5, 0x40);
    CHECK((u.status & ELK_INT_HIGH_TONE) == 0);
    /* Entering cassette output raises receive full. */
    elk_ula_write(&u, 7, ELK_COMMS_CASSETTE_OUT << 1);
    CHECK((u.status & ELK_INT_RECEIVE_FULL) != 0);
    elk_ula_write(&u, 4, 0x55);
    CHECK(u.tape_byte == 0x55);
}

static void test_rompage(void)
{
    elk_ula_t u;

    elk_ula_reset(&u, 1);
    elk_ula_write(&u, 5, 0x03);
    CHECK(u.rompage == 3);
    elk_ula_write(&u, 5, 0x0A);
    CHECK(u.rompage == 10);
    /* From a page in 8 to 11 only pages 8 to 15 can be chosen. */
    elk_ula_write(&u, 5, 0x02);
    CHECK(u.rompage == 10);
    elk_ula_write(&u, 5, 0x0C);
    CHECK(u.rompage == 12);
    elk_ula_write(&u, 5, 0x01);
    CHECK(u.rompage == 1);
}

static void test_registers(void)
{
    elk_ula_t u;

    elk_ula_reset(&u, 1);
    CHECK(u.start == 0x3000);
    elk_ula_write(&u, 2, 0xC0);
    elk_ula_write(&u, 3, 0x2A);
    CHECK(u.start == (0x2Au << 9 | 0x180u));
    CHECK(elk_ula_write(&u, 7, 0xC0 | (3 << 3) | (1 << 1)) == 1);
    CHECK(u.mode == 3 && u.motor == 1 && u.caps_led == 1);
    CHECK(u.comms == ELK_COMMS_SOUND);
    CHECK(elk_ula_write(&u, 6, 0x10) == 1 && u.divider == 0x10);
}

static void test_palette(void)
{
    elk_ula_t u;

    elk_ula_reset(&u, 1);
    for (unsigned r = 8; r < 16; r++)
    {
        elk_ula_write(&u, r, 0xFF);
    }
    for (unsigned p = 0; p < 16; p++)
    {
        CHECK(u.pen[p] == 0);
    }
    /* Pair 0: low register bit 0 is red of pen 0, high register bit 4 blue. */
    elk_ula_write(&u, 9, (uint8_t)~0x01u);
    CHECK(u.pen[0] == 1);
    elk_ula_write(&u, 8, (uint8_t)~0x10u);
    CHECK(u.pen[0] == 5);
    /* Pair 3 drives pens 1, 3, 9 and 11: bit 3 of the low register is the
     * red of pen 11. */
    elk_ula_write(&u, 15, (uint8_t)~0x08u);
    CHECK(u.pen[11] == 1);
    CHECK(u.pen[1] == 0 && u.pen[3] == 0 && u.pen[9] == 0);
    for (unsigned r = 8; r < 16; r++)
    {
        elk_ula_write(&u, r, 0x00);
    }
    for (unsigned p = 0; p < 16; p++)
    {
        CHECK(u.pen[p] == 7);
    }
}

static void set_white_black(elk_ula_t *u)
{
    for (unsigned r = 8; r < 16; r++)
    {
        elk_ula_write(u, r, 0xFF);
    }
    /* Pen 8 (logical colour 1 in two colour modes) white. */
    elk_ula_write(u, 8, (uint8_t)~0x44u);
    elk_ula_write(u, 9, (uint8_t)~0x04u);
}

static void test_mode0_line(void)
{
    elk_ula_t u;

    memset(ram, 0, sizeof ram);
    elk_ula_reset(&u, 1);
    set_white_black(&u);
    CHECK(u.pen[8] == 7);
    /* Mode 0: byte (x * 8 + row) holds eight pixels, msb first. */
    ram[0x3000 + 0] = 0x81;
    ram[0x3000 + 8] = 0xF0;
    elk_ula_write(&u, 7, 0 << 3);
    elk_ula_field_start(&u);
    elk_ula_draw_line(&u, ram, 0, line);
    CHECK(line[0] == 7 && line[1] == 0 && line[7] == 7);
    CHECK(line[8] == 7 && line[11] == 7 && line[12] == 0);
    CHECK(u.addr == 0x3001 && u.ra == 1);
    /* Eight lines make a character row of 640 bytes. */
    for (unsigned l = 1; l < 8; l++)
    {
        elk_ula_draw_line(&u, ram, l, line);
    }
    CHECK(u.addr == 0x3000 + 640 && u.ra == 0);
}

static void test_mode1_widths(void)
{
    elk_ula_t u;

    memset(ram, 0, sizeof ram);
    elk_ula_reset(&u, 1);
    for (unsigned r = 8; r < 16; r++)
    {
        elk_ula_write(&u, r, 0x00);
    }
    elk_ula_write(&u, 7, 1 << 3);
    /* Mode 1: bits 7 and 3 form the first pixel's pen (8 and 2). */
    ram[0x3000] = 0x80;
    elk_ula_field_start(&u);
    elk_ula_draw_line(&u, ram, 0, line);
    CHECK(line[0] == 7 && line[1] == 7);
    CHECK(line[2] == 7 && line[3] == 7);
    CHECK(u.pen[8] == u.pen[0]);
}

static void test_mode4_and_wrap(void)
{
    elk_ula_t u;

    memset(ram, 0, sizeof ram);
    elk_ula_reset(&u, 1);
    for (unsigned r = 8; r < 16; r++)
    {
        elk_ula_write(&u, r, 0x00);
    }
    elk_ula_write(&u, 7, 4 << 3);
    elk_ula_field_start(&u);
    for (unsigned l = 0; l < 8; l++)
    {
        elk_ula_draw_line(&u, ram, l, line);
    }
    CHECK(u.addr == 0x3000 + 320);
    CHECK(elk_mode_size(4) == 0x2800 && elk_mode_bytes(4) == 40);
    CHECK(elk_mode_size(7) == 0x2000 && elk_mode_lines(7) == 250);
    CHECK(elk_mode_row_lines(3) == 10 && elk_mode_row_lines(1) == 8);

    /* The counter wraps by the mode size past &8000. */
    elk_ula_write(&u, 7, 6 << 3);
    u.addr = 0x7F00;
    u.ra = 0;
    for (unsigned l = 0; l < 10; l++)
    {
        elk_ula_draw_line(&u, ram, l, line);
    }
    CHECK(u.addr == (uint16_t)(0x7F00 + 8 + 0x138 - 0x2000));
}

static void test_spaced_rows(void)
{
    elk_ula_t u;

    memset(ram, 0xFF, sizeof ram);
    elk_ula_reset(&u, 1);
    for (unsigned r = 8; r < 16; r++)
    {
        elk_ula_write(&u, r, 0x00);
    }
    elk_ula_write(&u, 7, 3 << 3);
    elk_ula_field_start(&u);
    for (unsigned l = 0; l < 8; l++)
    {
        elk_ula_draw_line(&u, ram, l, line);
    }
    /* The two spacing lines of a mode 3 row are blank and do not fetch. */
    elk_ula_draw_line(&u, ram, 8, line);
    CHECK(line[0] == 0 && line[639] == 0);
    CHECK(u.ra == 9);
    elk_ula_draw_line(&u, ram, 9, line);
    CHECK(u.ra == 0 && u.addr == 0x3000 + 8 + 0x278);
    /* Lines past the last with pixels are blank. */
    u.ra = 0;
    elk_ula_draw_line(&u, ram, 251, line);
    CHECK(line[0] == 0);
}

int main(void)
{
    test_interrupts();
    test_rompage();
    test_registers();
    test_palette();
    test_mode0_line();
    test_mode1_widths();
    test_mode4_and_wrap();
    test_spaced_rows();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("elk ula tests passed\n");
    return 0;
}
