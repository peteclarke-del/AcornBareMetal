#include "acorn_machine.h"
#include "bbc_machine_internal.h"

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

static uint8_t disc[80 * 10 * 256];

static void bus_write(acorn_machine_t *m, uint16_t addr, uint8_t value)
{
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, addr, &value, 1) == 0);
}

static acorn_machine_t *make(acorn_kind_t kind, bbc_model_t model)
{
    acorn_machine_t *m = acorn_machine_create(kind);

    if (kind == ACORN_BBC)
    {
        bbc_machine_set_model(acorn_machine_bbc(m), model);
    }
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    return m;
}

/* A status read twice, with the machine running between, changes nothing. */
static void test_read_only(void)
{
    acorn_machine_t *m = make(ACORN_BBC, BBC_MODEL_B);
    acorn_machine_t *twin = make(ACORN_BBC, BBC_MODEL_B);
    acorn_status_t s;

    for (int i = 0; i < 4; i++)
    {
        acorn_machine_status(m, &s);
    }
    acorn_machine_run_field(m);
    acorn_machine_run_field(twin);
    CHECK(acorn_machine_cycles(m) == acorn_machine_cycles(twin));
    CHECK(acorn_machine_pc(m) == acorn_machine_pc(twin));
    acorn_machine_destroy(m);
    acorn_machine_destroy(twin);
}

static void test_bbc_leds_tape(bbc_model_t model)
{
    acorn_machine_t *m = make(ACORN_BBC, model);
    acorn_status_t s;

    acorn_machine_status(m, &s);
    CHECK((s.has & ACORN_STATUS_HAS_CAPS) != 0u);
    CHECK((s.has & ACORN_STATUS_HAS_SHIFT) != 0u);
    CHECK((s.has & ACORN_STATUS_HAS_TAPE) != 0u);
    CHECK((s.has & ACORN_STATUS_HAS_MMC) == 0u);
    CHECK(s.tape_pos_x10 == ACORN_STATUS_TAPE_NONE);
    /* The addressable latch, active low: bit 6 caps, bit 7 shift. */
    acorn_machine_bbc(m)->system_rom_active = 1;
    bus_write(m, 0xFE42, 0x0F);
    bus_write(m, 0xFE40, 0x06);
    bus_write(m, 0xFE40, 0x0F);
    acorn_machine_status(m, &s);
    CHECK(s.caps == 1 && s.shift == 0);
    bus_write(m, 0xFE40, 0x0E);
    bus_write(m, 0xFE40, 0x07);
    acorn_machine_status(m, &s);
    CHECK(s.caps == 0 && s.shift == 1);
    CHECK(s.tape_motor == 0);
    bus_write(m, 0xFE10, 0x80);
    acorn_machine_status(m, &s);
    CHECK(s.tape_motor == 1);
    bus_write(m, 0xFE10, 0x00);
    acorn_machine_status(m, &s);
    CHECK(s.tape_motor == 0);
    acorn_machine_destroy(m);
}

static void test_electron_leds_tape(void)
{
    acorn_machine_t *m = make(ACORN_ELECTRON, BBC_MODEL_B);
    acorn_status_t s;

    acorn_machine_status(m, &s);
    CHECK((s.has & ACORN_STATUS_HAS_CAPS) != 0u);
    CHECK((s.has & ACORN_STATUS_HAS_SHIFT) == 0u);
    CHECK((s.has & ACORN_STATUS_HAS_TAPE) != 0u);
    CHECK((s.has & ~(ACORN_STATUS_HAS_CAPS | ACORN_STATUS_HAS_TAPE)) == 0u);
    bus_write(m, 0xFE07, 0x80);
    acorn_machine_status(m, &s);
    CHECK(s.caps == 1 && s.tape_motor == 0);
    bus_write(m, 0xFE07, 0x40);
    acorn_machine_status(m, &s);
    CHECK(s.caps == 0 && s.tape_motor == 1);
    acorn_machine_destroy(m);
}

static void test_tape_position(void)
{
    acorn_machine_t *m = make(ACORN_BBC, BBC_MODEL_B);
    acorn_status_t s;

    CHECK(acorn_machine_load_tape(m, (const uint8_t *)"1000 1\n", 7) == 0);
    acorn_machine_status(m, &s);
    CHECK(s.tape_pos_x10 != ACORN_STATUS_TAPE_NONE);
    CHECK(s.tape_pos_x10 == 0);
    acorn_machine_destroy(m);
}

/* Drive each 8271 data transfer and see the right drive's count move. */
static void test_8271(void)
{
    acorn_machine_t *m = make(ACORN_BBC, BBC_MODEL_B);
    bbc_machine_t *b = acorn_machine_bbc(m);
    acorn_status_t s;

    CHECK(acorn_machine_insert_disc(m, 1, disc, sizeof disc, 1, BBC_DISC_DFS,
                                    1) == 0);
    acorn_machine_status(m, &s);
    CHECK((s.has & (ACORN_STATUS_HAS_DRIVE0 << 0)) != 0u);
    CHECK((s.has & (ACORN_STATUS_HAS_DRIVE0 << 1)) != 0u);
    CHECK((s.has & (ACORN_STATUS_HAS_DRIVE0 << 2)) == 0u);
    CHECK(s.drive[0].loaded == 0 && s.drive[1].loaded == 1);
    CHECK(s.drive[1].io_count == 0);
    b->fdc.unit = 1;
    b->fdc.status = 0x0Cu;
    (void)i8271_read(&b->fdc, 4, b->cycles);
    acorn_machine_status(m, &s);
    CHECK(s.drive[1].io_count == 1 && s.drive[0].io_count == 0);
    CHECK(s.drive[1].io_write == 0);
    b->fdc.status = 0x0Cu;
    i8271_write(&b->fdc, 4, 0x55, b->cycles);
    acorn_machine_status(m, &s);
    CHECK(s.drive[1].io_count == 2 && s.drive[1].io_write == 1);
    acorn_machine_destroy(m);
}

/* A Read Sector on a 1770 drive moves bytes, lights the motor and counts. */
static void test_1770(bbc_model_t model)
{
    acorn_machine_t *m = make(ACORN_BBC, model);
    bbc_machine_t *b = acorn_machine_bbc(m);
    acorn_status_t s;
    uint64_t now = b->cycles;

    CHECK(acorn_machine_insert_disc(m, 0, disc, sizeof disc, 1, BBC_DISC_DFS,
                                    1) == 0);
    wd1770_select(&b->wdc, 0, 0, 0, now);
    wd1770_write(&b->wdc, 2, 1, now);
    wd1770_write(&b->wdc, 0, 0x80, now);
    for (int i = 0; i < 200000 && b->wdc.drq == 0; i++)
    {
        now += 16;
        wd1770_run(&b->wdc, now);
    }
    CHECK(b->wdc.drq != 0);
    acorn_machine_status(m, &s);
    CHECK(s.drive[0].loaded == 1 && s.drive[1].loaded == 0);
    CHECK(s.drive[0].motor == 1 && s.drive[1].motor == 0);
    CHECK(s.drive[0].io_count == 0);
    (void)wd1770_read(&b->wdc, 3, now);
    acorn_machine_status(m, &s);
    CHECK(s.drive[0].io_count == 1 && s.drive[0].io_write == 0);
    CHECK(s.drive[1].io_count == 0);
    acorn_machine_destroy(m);
}

/* The Electron's Plus 3 writes a sector through the bus. */
static void test_electron_plus3(void)
{
    acorn_machine_t *m = make(ACORN_ELECTRON, BBC_MODEL_B);
    acorn_status_t s;

    acorn_machine_status(m, &s);
    CHECK((s.has & ACORN_STATUS_HAS_DRIVE0) == 0u);
    acorn_machine_set_expansions(m, ELK_EXP_PLUS3);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    CHECK(acorn_machine_insert_disc(m, 0, disc, sizeof disc, 1, BBC_DISC_DFS,
                                    1) == 0);
    acorn_machine_status(m, &s);
    CHECK((s.has & ACORN_STATUS_HAS_DRIVE0) != 0u);
    CHECK((s.has & (ACORN_STATUS_HAS_DRIVE0 << 1)) != 0u);
    CHECK(s.drive[0].loaded == 1);
    bus_write(m, 0xFCC0, 0x29);
    bus_write(m, 0xFCC6, 1);
    bus_write(m, 0xFCC4, 0xA0);
    for (int i = 0; i < 400000 && s.drive[0].io_count == 0; i++)
    {
        uint8_t st = 0;

        acorn_machine_run_cycles(m, 8);
        acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFCC4, &st, 1);
        if ((st & 0x02u) != 0u)
        {
            bus_write(m, 0xFCC7, 0xAA);
        }
        acorn_machine_status(m, &s);
    }
    CHECK(s.drive[0].motor == 1);
    CHECK(s.drive[0].io_count >= 1 && s.drive[0].io_write == 1);
    CHECK(s.drive[1].io_count == 0);
    acorn_machine_destroy(m);
}

int main(void)
{
    test_read_only();
    test_bbc_leds_tape(BBC_MODEL_B);
    test_bbc_leds_tape(BBC_MODEL_BPLUS);
    test_bbc_leds_tape(BBC_MODEL_MASTER128);
    test_electron_leds_tape();
    test_tape_position();
    test_8271();
    test_1770(BBC_MODEL_BPLUS);
    test_1770(BBC_MODEL_MASTER128);
    test_electron_plus3();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("acorn status tests passed\n");
    return 0;
}
