#include "../../../src/emulator/bbc/bbc_machine.c"

#include <stdio.h>

/* Printer capture, disc insertion and the MMB card on the BBC machine. */

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

/* A machine whose ROM is all NOPs, so it can run without a system image. */
static bbc_machine_t *machine(bbc_model_t model)
{
    static uint8_t rom[2u * BBC_MACHINE_ROM_SIZE];
    bbc_machine_t *m = bbc_machine_create();

    memset(rom, 0xEA, sizeof(rom));
    bbc_machine_set_model(m, model);
    CHECK(bbc_machine_load_system_rom(m, rom, sizeof(rom)) == 0);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    return m;
}

/* The printer port is the user VIA's port A with CA2 as the strobe: CA2
 * driven low then high by PCR takes the byte. */
static void strobe(bbc_machine_t *m, uint8_t byte)
{
    bbc_via_write(m, &m->uservia, 0x3, 0xFF, 1);  /* DDRA all outputs */
    bbc_via_write(m, &m->uservia, 0xC, 0x0C, 1);  /* CA2 manual low */
    bbc_via_write(m, &m->uservia, 0x1, byte, 1);
    bbc_via_write(m, &m->uservia, 0xC, 0x0E, 1);  /* CA2 manual high */
}

static void test_printer(void)
{
    bbc_machine_t *m = machine(BBC_MODEL_B);
    size_t n = 99;
    const uint8_t *p;

    CHECK(bbc_machine_printer_bytes(NULL, &n) == NULL && n == 0);
    CHECK(bbc_machine_printer_strobes(NULL) == 0);
    bbc_machine_set_printer_ack(NULL, 1);

    strobe(m, 'H');
    bbc_via_write(m, &m->uservia, 0xC, 0x0C, 1);
    bbc_via_write(m, &m->uservia, 0x1, 'i', 1);
    bbc_via_write(m, &m->uservia, 0xC, 0x0E, 1);
    p = bbc_machine_printer_bytes(m, &n);
    CHECK(p != NULL && n == 2 && p[0] == 'H' && p[1] == 'i');
    CHECK(bbc_machine_printer_strobes(m) == 2);
    bbc_machine_printer_bytes(m, NULL);

    /* A strobe with no acknowledge enabled waits; enabling the
     * acknowledge afterwards raises CA1 (IFR bit 1) 100 cycles on. */
    CHECK((m->uservia.ifr & 0x02u) == 0);
    bbc_machine_set_printer_ack(m, 1);
    CHECK(m->printer_ack_pending == 1 && m->printer_pending == 0);
    bbc_machine_run_cycles(m, 200);
    CHECK((m->uservia.ifr & 0x02u) != 0);

    /* With the acknowledge already on, each strobe schedules its own. */
    m->uservia.ifr &= (uint8_t)~0x02u;
    strobe(m, 'x');
    bbc_via_write(m, &m->uservia, 0xC, 0x0C, 1);
    bbc_via_write(m, &m->uservia, 0xC, 0x0E, 1);
    bbc_machine_run_cycles(m, 200);
    CHECK((m->uservia.ifr & 0x02u) != 0);
    free(m);
}

static void test_disc(void)
{
    static uint8_t img[2 * 10 * 256 * 40];
    bbc_machine_t *m = machine(BBC_MODEL_B);
    size_t size = 0;
    int adfs = 7;

    CHECK(bbc_machine_insert_disc(NULL, 0, img, sizeof(img), 2, BBC_DISC_DFS, 1) == -1);
    CHECK(bbc_machine_disc_image(NULL, 0, &size, &adfs) == NULL);
    CHECK(bbc_machine_take_disc_dirty(NULL, 0) == 0);
    bbc_machine_eject_disc(NULL, 0);

    /* The 8271 of the Model B takes DFS only. */
    CHECK(bbc_machine_insert_disc(m, 0, img, sizeof(img), 2, BBC_DISC_ADFS, 1) == -1);
    CHECK(bbc_machine_insert_disc(m, 0, img, sizeof(img), 2, BBC_DISC_DFS, 1) == 0);
    CHECK(bbc_machine_disc_image(m, 0, &size, &adfs) == img);
    CHECK(size == sizeof(img) && adfs == 0);
    CHECK(bbc_machine_disc_image(m, 2, &size, &adfs) == NULL);
    CHECK(bbc_machine_disc_image(m, -1, &size, &adfs) == NULL);

    CHECK(bbc_machine_take_disc_dirty(m, 0) == 0);
    m->fdc.drive[0].dirty = 1;
    CHECK(bbc_machine_take_disc_dirty(m, 0) == 1);
    CHECK(bbc_machine_take_disc_dirty(m, 0) == 0);
    CHECK(bbc_machine_take_disc_dirty(m, 9) == 0);

    bbc_machine_eject_disc(m, 0);
    CHECK(bbc_machine_disc_image(m, 0, &size, &adfs) == NULL);
    free(m);

    /* The 1770 of the B+ and Master takes both layouts. */
    m = machine(BBC_MODEL_MASTER128);
    CHECK(bbc_machine_insert_disc(m, 0, img, sizeof(img), 2, BBC_DISC_DFS, 1) == 0);
    CHECK(bbc_machine_disc_image(m, 0, &size, &adfs) == img && adfs == 0);
    CHECK(bbc_machine_insert_disc(m, 1, img, sizeof(img), 2, BBC_DISC_ADFS, 0) == 0);
    CHECK(bbc_machine_disc_image(m, 1, &size, &adfs) == img && adfs == 1);
    m->wdc.drive[1].dirty = 1;
    CHECK(bbc_machine_take_disc_dirty(m, 1) == 1);
    CHECK(bbc_machine_take_disc_dirty(m, 1) == 0);
    bbc_machine_eject_disc(m, 1);
    CHECK(bbc_machine_disc_image(m, 1, &size, &adfs) == NULL);
    free(m);
}

typedef struct
{
    uint8_t *bytes;
    size_t size;
} ram_t;

static int ram_read(void *ctx, uint64_t off, uint8_t *buf, size_t len)
{
    ram_t *r = ctx;

    if (off + len > r->size)
    {
        return -1;
    }
    memcpy(buf, r->bytes + off, len);
    return 0;
}

static int ram_write(void *ctx, uint64_t off, const uint8_t *buf, size_t len)
{
    ram_t *r = ctx;

    if (off + len > r->size)
    {
        return -1;
    }
    memcpy(r->bytes + off, buf, len);
    return 0;
}

static void test_mmb(void)
{
    static uint8_t store[64 * 512];
    ram_t ram = {store, sizeof(store)};
    mmc_backing_t b = {&ram, ram_read, ram_write, sizeof(store)};
    mmc_backing_t tiny = {&ram, ram_read, ram_write, 100};
    bbc_machine_t *m = machine(BBC_MODEL_B);

    CHECK(bbc_machine_attach_mmb(NULL, &b, 1) == -1);
    CHECK(bbc_machine_attach_mmb(m, NULL, 1) == -1);
    CHECK(bbc_machine_attach_mmb(m, &tiny, 1) == -1);
    CHECK(m->mmc_attached == 0);

    /* On the user port the card pins CB1 high and the user port device is
     * the card's wiring. */
    CHECK(bbc_machine_attach_mmb(m, &b, 1) == 0);
    CHECK(m->mmc_attached == 1 && m->user_cb1_pinned == 1);
    CHECK(m->user_dev.lines != NULL);
    bbc_machine_detach_mmb(m);
    CHECK(m->mmc_attached == 0 && m->user_cb1_pinned == 0);
    CHECK(m->user_dev.lines == NULL);
    bbc_machine_detach_mmb(m);
    bbc_machine_detach_mmb(NULL);
    free(m);

    /* With the Master's MASTER SD fitted the card goes there instead. */
    m = machine(BBC_MODEL_MASTER128);
    bbc_machine_set_mastersd(m, 1);
    CHECK(bbc_machine_attach_mmb(m, &b, 0) == 0);
    CHECK(m->mmc_attached == 0 && m->msd.card_attached == 1);
    bbc_machine_detach_mmb(m);
    CHECK(m->msd.card_attached == 0);
    free(m);
}

int main(void)
{
    test_printer();
    test_disc();
    test_mmb();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("bbc media tests passed\n");
    return 0;
}
