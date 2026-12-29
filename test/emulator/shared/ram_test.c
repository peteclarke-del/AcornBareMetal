#include "acorn_machine.h"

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

static uint8_t os[0x4000];

/* Installs 'code' at &C000 as the reset code, ending in a jump to itself. */
static void install(acorn_machine_t *m, const uint8_t *code, size_t len)
{
    memset(os, 0xEA, sizeof os);
    memcpy(os, code, len);
    os[len] = 0x4C;
    os[len + 1] = (uint8_t)(0xC000u + len);
    os[len + 2] = 0xC0;
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    CHECK(acorn_machine_load_system_rom(m, os, sizeof os) == 0);
}

/* Select bank 'bank' through 'sel', read &8000 to &70, write 'v' there and
 * read it back to &71. */
static void probe(acorn_machine_t *m, uint16_t sel, uint8_t bank, uint8_t v)
{
    const uint8_t code[] = {0xA9, 0x00, 0x85, 0x70, 0x85, 0x71,
                            0xA9, bank, 0x8D, (uint8_t)sel,
                            (uint8_t)(sel >> 8), 0xAD, 0x00, 0x80,
                            0x85, 0x70, 0xA9, v, 0x8D, 0x00,
                            0x80, 0xAD, 0x00, 0x80, 0x85, 0x71};

    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
}

static void locked_bank(acorn_machine_t *m, uint16_t sel)
{
    acorn_machine_set_slot_ram(m, 3);
    probe(m, sel, 3, 0xAA);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x00);
    CHECK(acorn_machine_peek_memory(m, 0x71) == 0xAA);

    acorn_machine_set_slot_lock(m, 3, 1);
    probe(m, sel, 3, 0x55);
    CHECK(acorn_machine_peek_memory(m, 0x71) ==
          acorn_machine_peek_memory(m, 0x70));
    CHECK(acorn_machine_peek_memory(m, 0x71) != 0x55);

    acorn_machine_set_slot_lock(m, 3, 0);
    probe(m, sel, 3, 0x55);
    CHECK(acorn_machine_peek_memory(m, 0x71) == 0x55);
}

static void nv_bank(acorn_machine_t *m, uint16_t sel)
{
    acorn_machine_set_slot_ram(m, 3);
    acorn_machine_set_slot_nv(m, 3, 1);
    probe(m, sel, 3, 0x33);
    probe(m, sel, 3, 0x44);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x33);
    acorn_machine_set_slot_nv(m, 3, 0);
    probe(m, sel, 3, 0x44);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x00);
}

/* Writes 'v' to 'addr', then reads 'check' into &70 */
static void write_read(acorn_machine_t *m, uint16_t addr, uint8_t v,
                       uint16_t check)
{
    const uint8_t code[] = {0xA9, v, 0x8D, (uint8_t)addr, (uint8_t)(addr >> 8),
                            0xAD, (uint8_t)check, (uint8_t)(check >> 8),
                            0x85, 0x70};

    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
}

/* Model B with 16K: A14 is not decoded, so the halves alias. */
static void model_b_16k(acorn_machine_t *m, int kb)
{
    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    bbc_machine_set_ram_kb(acorn_machine_bbc(m), kb);
    /* Both halves start with the same blank screen. */
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    CHECK(acorn_machine_peek_memory(m, 0x7C00) == 0x20);
    CHECK(acorn_machine_peek_memory(m, 0x3C00) == (kb == 16 ? 0x20 : 0x00));
    write_read(m, 0x0900, 0x5A, 0x4900);
    CHECK((acorn_machine_peek_memory(m, 0x70) == 0x5A) == (kb == 16));
    write_read(m, 0x7C00, 0xA5, 0x3C00);
    CHECK((acorn_machine_peek_memory(m, 0x70) == 0xA5) == (kb == 16));
    write_read(m, 0x3000, 0x11, 0x3000);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x11);
}

/* The B+128 has RAM in banks 0, 1, 12 and 13; the B+64 has none. */
static void bplus_128(acorn_machine_t *m, int kb)
{
    static const uint8_t k_banks[4] = {0, 1, 12, 13};

    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_BPLUS);
    bbc_machine_set_ram_kb(acorn_machine_bbc(m), kb);
    for (int i = 0; i < 4; i++)
    {
        probe(m, 0xFE30, k_banks[i], (uint8_t)(0x40 + i));
        CHECK((acorn_machine_peek_memory(m, 0x71) == 0x40 + i) == (kb == 128));
    }
    probe(m, 0xFE30, 4, 0x77);
    CHECK(acorn_machine_peek_memory(m, 0x71) != 0x77);
}

/* A main-RAM board switched on at 'on' and off at 'off': &3000 and up
 * change with the latch, &2FFF does not. latch 0 is no board. */
static void main_ram(int latch, uint16_t on, uint16_t off, int expect)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    const uint8_t code[] = {0xA9, 0x11, 0x8D, 0x00, 0x30,
                            0x8D, (uint8_t)on, (uint8_t)(on >> 8),
                            0xA9, 0x22, 0x8D, 0x00, 0x30,
                            0xA9, 0x33, 0x8D, 0xFF, 0x2F,
                            0xAD, 0x00, 0x30, 0x85, 0x70,
                            0x8D, (uint8_t)off, (uint8_t)(off >> 8),
                            0xAD, 0x00, 0x30, 0x85, 0x71,
                            0xAD, 0xFF, 0x2F, 0x85, 0x72};

    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    acorn_machine_set_main_ram(m, latch);
    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x22);
    CHECK(acorn_machine_peek_memory(m, 0x71) == (expect ? 0x11 : 0x22));
    CHECK(acorn_machine_peek_memory(m, 0x72) == 0x33);
    acorn_machine_destroy(m);
}

/* The Watford card's &FFFC swaps the whole 32K, zero page included. */
static void we32k_whole(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    const uint8_t code[] = {0xA9, 0x44, 0x85, 0x80,
                            0x8D, 0xFC, 0xFF,
                            0xA9, 0x55, 0x85, 0x80,
                            0x8D, 0xFE, 0xFF,
                            0xA5, 0x80, 0x8D, 0x00, 0x09,
                            0x8D, 0xFC, 0xFF,
                            0xA5, 0x80, 0x8D, 0x01, 0x09};

    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    acorn_machine_set_main_ram(m, BBC_XRAM_WE32K);
    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_peek_memory(m, 0x0901) == 0x55);
    acorn_machine_set_main_ram(m, BBC_XRAM_NONE);
    CHECK(acorn_machine_peek_memory(m, 0x0900) == 0x44);
    acorn_machine_destroy(m);
}

/* &FFFD is not a state of the Watford card: no support ROM writes it and
 * the card ignores it, so board RAM stays selected. */
static void we32k_fffd(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    const uint8_t code[] = {0xA9, 0x00, 0x8D, 0xFF, 0xFF,
                            0xA9, 0xAA, 0x8D, 0x00, 0x50,
                            0x8D, 0xFD, 0xFF,
                            0xAD, 0x00, 0x50, 0x85, 0x70,
                            0x8D, 0xFE, 0xFF,
                            0xAD, 0x00, 0x50, 0x85, 0x71};

    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    acorn_machine_set_main_ram(m, BBC_XRAM_WE32K);
    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0xAA);
    CHECK(acorn_machine_peek_memory(m, 0x71) == 0x00);
    acorn_machine_destroy(m);
}

/* ABR: &FCDD locks the first bank and &FCDC unlocks it again; the other
 * bank, and the state over a reset, are left alone. */
static void abr_locks(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_ELECTRON);
    const uint8_t code[] = {0xA9, 0x00, 0x85, 0x70, 0x85, 0x71, 0x85, 0x72,
                            0xA9, 0x02, 0x8D, 0x05, 0xFE,
                            0xA9, 0x11, 0x8D, 0x00, 0x80,
                            0x8D, 0xDD, 0xFC,
                            0xA9, 0x22, 0x8D, 0x00, 0x80,
                            0xAD, 0x00, 0x80, 0x85, 0x70,
                            0x8D, 0xDC, 0xFC,
                            0xA9, 0x33, 0x8D, 0x00, 0x80,
                            0xAD, 0x00, 0x80, 0x85, 0x71};

    acorn_machine_set_slot_ram(m, 2);
    acorn_machine_set_slot_ram(m, 3);
    acorn_machine_set_abr(m, 0, 2);
    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x11);
    CHECK(acorn_machine_peek_memory(m, 0x71) == 0x33);
    acorn_machine_destroy(m);
}

/* ElkSD128: bank 7 starts locked and &FC82 bit 7 opens it; the top of a
 * locked bank still takes writes. */
static void sd128_locks(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_ELECTRON);
    const uint8_t code[] = {0xA9, 0x00, 0x85, 0x70, 0x85, 0x71, 0x85, 0x72,
                            0xA9, 0x07, 0x8D, 0x05, 0xFE,
                            0xA9, 0x11, 0x8D, 0x00, 0x80,
                            0xAD, 0x00, 0x80, 0x85, 0x70,
                            0xA9, 0x33, 0x8D, 0x00, 0xB7,
                            0xAD, 0x00, 0xB7, 0x85, 0x72,
                            0xA9, 0x80, 0x8D, 0x82, 0xFC,
                            0xA9, 0x22, 0x8D, 0x00, 0x80,
                            0xAD, 0x00, 0x80, 0x85, 0x71};

    acorn_machine_set_slot_ram(m, 7);
    acorn_machine_set_sd(m, 2);
    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x00);
    CHECK(acorn_machine_peek_memory(m, 0x72) == 0x33);
    CHECK(acorn_machine_peek_memory(m, 0x71) == 0x22);
    acorn_machine_destroy(m);
}

/* ElkSD Plus 1: ROM below &B600, RAM above, kept clear over a cold reset. */
static void top_ram(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_ELECTRON);
    uint8_t rom[0x4000];
    const uint8_t code[] = {0xA9, 0x00, 0x85, 0x70, 0x85, 0x71,
                            0xA9, 0x03, 0x8D, 0x05, 0xFE,
                            0xA9, 0x11, 0x8D, 0x00, 0x80,
                            0xAD, 0x00, 0x80, 0x85, 0x70,
                            0xA9, 0x22, 0x8D, 0x00, 0xB6,
                            0xAD, 0x00, 0xB6, 0x85, 0x71};

    memset(rom, 0x42, sizeof rom);
    CHECK(acorn_machine_set_slot_rom(m, 3, rom, sizeof rom) == 0);
    acorn_machine_set_top_ram(m, 3, 0x3600u);
    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x42);
    CHECK(acorn_machine_peek_memory(m, 0x71) == 0x22);
    acorn_machine_destroy(m);
}

/* An 8 KB ROM appears twice in its 16 KB slot. */
static void half_rom(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    uint8_t rom[0x2000];
    const uint8_t code[] = {0xA9, 0x05, 0x8D, 0x30, 0xFE,
                            0xAD, 0x00, 0x80, 0x85, 0x70,
                            0xAD, 0x00, 0xA0, 0x85, 0x71};

    memset(rom, 0x5A, sizeof rom);
    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    CHECK(acorn_machine_set_slot_rom(m, 5, rom, sizeof rom) == 0);
    CHECK(acorn_machine_set_slot_rom(m, 6, rom, 0x1000) == -1);
    install(m, code, sizeof code);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_peek_memory(m, 0x70) == 0x5A);
    CHECK(acorn_machine_peek_memory(m, 0x71) == 0x5A);
    acorn_machine_destroy(m);
}

int main(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);

    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    locked_bank(m, 0xFE30);
    nv_bank(m, 0xFE30);
    acorn_machine_destroy(m);

    for (int kb = 16; kb <= 32; kb += 16)
    {
        m = acorn_machine_create(ACORN_BBC);
        model_b_16k(m, kb);
        acorn_machine_destroy(m);
    }
    for (int kb = 64; kb <= 128; kb += 64)
    {
        m = acorn_machine_create(ACORN_BBC);
        bplus_128(m, kb);
        acorn_machine_destroy(m);
    }

    main_ram(BBC_XRAM_NONE, 0xFFFF, 0xFFFE, 0);
    main_ram(BBC_XRAM_WE32K, 0xFFFF, 0xFFFE, 1);
    main_ram(BBC_XRAM_ARIES, 0xFFFF, 0xFFFE, 1);
    main_ram(BBC_XRAM_MEMEX, 0xD000, 0xC000, 1);
    we32k_whole();
    we32k_fffd();

    half_rom();
    abr_locks();
    sd128_locks();
    top_ram();
    m = acorn_machine_create(ACORN_ELECTRON);
    locked_bank(m, 0xFE05);
    acorn_machine_destroy(m);

    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("ram tests passed\n");
    return 0;
}
