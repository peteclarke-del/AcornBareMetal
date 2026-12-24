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
