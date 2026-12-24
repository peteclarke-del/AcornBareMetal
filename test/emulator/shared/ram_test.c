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

int main(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);

    bbc_machine_set_model(acorn_machine_bbc(m), BBC_MODEL_B);
    locked_bank(m, 0xFE30);
    nv_bank(m, 0xFE30);
    acorn_machine_destroy(m);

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
