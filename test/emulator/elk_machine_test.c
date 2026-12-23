#include "elk_machine.h"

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

static uint8_t os[ELK_ROM_SIZE];

/* An OS image whose reset code is 'code', ending in JMP to itself. */
static void load(elk_machine_t *m, const uint8_t *code, size_t len)
{
    memset(os, 0xEA, sizeof os);
    memcpy(os, code, len);
    os[len] = 0x4C;
    os[len + 1] = (uint8_t)(0xC000 + len);
    os[len + 2] = 0xC0;
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    CHECK(elk_machine_load_system_rom(m, os, sizeof os) == 0);
    elk_machine_reset(m, BBC_MACHINE_RESET_COLD);
}

static void test_sound(void)
{
    /* LDA #15, STA &FE06, LDA #2, STA &FE07: sound mode, divider 15, so the
     * square wave is 1 MHz / (32 * 16) = 1953 Hz. */
    static const uint8_t code[] = {0xA9, 0x0F, 0x8D, 0x06, 0xFE,
                                   0xA9, 0x02, 0x8D, 0x07, 0xFE};
    elk_machine_t *m = elk_machine_create();
    static int16_t buf[60000];
    size_t n = 0;
    unsigned edges = 0;

    load(m, code, sizeof code);
    elk_machine_run_field(m);
    (void)elk_machine_take_audio(m, buf, 60000);
    for (int i = 0; i < 50; i++)
    {
        elk_machine_run_field(m);
        n += elk_machine_take_audio(m, buf + n, 60000 - n);
    }
    CHECK(n > 47900 && n < 48000);
    for (size_t i = 1; i < n; i++)
    {
        if (buf[i - 1] < 0 && buf[i] >= 0)
        {
            edges++;
        }
    }
    /* 50 fields last 0.9984 s. */
    CHECK(edges > 1900 && edges < 2000);
    elk_machine_destroy(m);
}

static void test_keyboard_read(void)
{
    /* Select ROM page 8, read the keyboard with A12 low and A0 low, and
     * store it in RAM. LDA #8, STA &FE05, LDA &8000 + &2FFF... the address
     * has every line high except A12 and A0: &BFFE & ~&1000 = &AFFE. */
    static const uint8_t code[] = {0xA9, 0x08, 0x8D, 0x05, 0xFE,
                                   0xAD, 0xFE, 0xAF, 0x8D, 0x00, 0x03,
                                   0x4C, 0x05, 0xC0};
    elk_machine_t *m = elk_machine_create();

    load(m, code, sizeof code);
    /* Key 4 * 12 + 2 is column 12 row 2, the A key. */
    CHECK(elk_machine_key(m, 4 * 12 + 2, 1) == 0);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x04);
    elk_machine_run_cycles(m, 400000);
    elk_machine_reset(m, BBC_MACHINE_RESET_BREAK);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x04);
    CHECK(elk_machine_key(m, ELK_KEY_BREAK, 1) == 0);
    CHECK(elk_machine_key(m, 4 * 12 + 2, 0) == 0);
    elk_machine_destroy(m);
}

static void test_rom_paging(void)
{
    static const uint8_t rom[16] = {0x11, 0x22};
    /* Select slot 4, read its first byte into &0300. */
    static const uint8_t code[] = {0xA9, 0x04, 0x8D, 0x05, 0xFE,
                                   0xAD, 0x00, 0x80, 0x8D, 0x00, 0x03};
    elk_machine_t *m = elk_machine_create();

    load(m, code, sizeof code);
    CHECK(elk_machine_set_slot_rom(m, 4, rom, sizeof rom) == 0);
    CHECK(elk_machine_set_slot_rom(m, 8, rom, sizeof rom) == -1);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x11);
    elk_machine_destroy(m);
}

static void test_plus3_registers(void)
{
    /* Write &55 to the WD1770 track register and read it back. */
    static const uint8_t code[] = {0xA9, 0x29, 0x8D, 0xC0, 0xFC, 0xA9, 0x55,
                                   0x8D, 0xC5, 0xFC, 0xAD, 0xC5, 0xFC,
                                   0x8D, 0x00, 0x03};
    elk_machine_t *m = elk_machine_create();

    load(m, code, sizeof code);
    elk_machine_set_expansions(m, ELK_EXP_PLUS3);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x55);
    elk_machine_destroy(m);

    m = elk_machine_create();
    load(m, code, sizeof code);
    elk_machine_run_cycles(m, 400);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0xFF);
    elk_machine_destroy(m);
}

static void test_plus1(void)
{
    /* Start a conversion of channel 2, read the status at once and after a
     * delay, then the result and the fire buttons. */
    static const uint8_t code[] = {
        0xA9, 0x02, 0x8D, 0x70, 0xFC,       /* LDA #2, STA &FC70 */
        0xAD, 0x72, 0xFC, 0x8D, 0x00, 0x03, /* status into &0300 */
        0xA2, 0x00, 0xCA, 0xD0, 0xFD,       /* delay: DEX, BNE */
        0xAD, 0x72, 0xFC, 0x8D, 0x01, 0x03, /* status into &0301 */
        0xAD, 0x70, 0xFC, 0x8D, 0x02, 0x03, /* result into &0302 */
        0xA9, 0x8A, 0x8D, 0x71, 0xFC};      /* printer byte */
    uint8_t cart[16384] = {0x77};
    elk_machine_t *m = elk_machine_create();
    size_t n = 0;

    load(m, code, sizeof code);
    elk_machine_set_expansions(m, ELK_EXP_PLUS1);
    elk_machine_set_joystick(m, 2, 200);
    elk_machine_set_fire(m, 0, 1);
    elk_machine_run_cycles(m, 4000);
    CHECK(elk_machine_peek_memory(m, 0x0300) == 0x6F);
    CHECK(elk_machine_peek_memory(m, 0x0301) == 0x2F);
    CHECK(elk_machine_peek_memory(m, 0x0302) == 200);
    CHECK(elk_machine_printer_bytes(m, &n)[0] == 0x8A && n == 1);
    CHECK(elk_machine_printer_strobes(m) == 1);

    CHECK(elk_machine_set_cartridge(m, 1, cart, sizeof cart) == 0);
    CHECK(elk_machine_set_cartridge(m, 2, cart, sizeof cart) == -1);
    elk_machine_destroy(m);
}

int main(void)
{
    test_sound();
    test_keyboard_read();
    test_rom_paging();
    test_plus3_registers();
    test_plus1();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("elk machine tests passed\n");
    return 0;
}
