#include "bus_scsi.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static bus1m_t *bus;

static void put(unsigned reg, uint8_t v)
{
    bus1m_write(bus, 0xFC40u + reg, v, 0);
}

static uint8_t get(unsigned reg)
{
    uint8_t v = 0;

    CHECK(bus1m_read(bus, 0xFC40u + reg, 0, 1, &v) == 1);
    return v;
}

/* Select the target and send a command; leaves the bus in the next phase. */
static void send(const uint8_t *cmd, unsigned n)
{
    put(0, 0x01);
    put(2, 0x01);
    for (unsigned i = 0; i < n; i++) {
        put(0, cmd[i]);
    }
}

/* Read the status and message bytes that end every command. */
static unsigned finish(void)
{
    unsigned status = get(0);
    unsigned message = get(0);

    CHECK(message == 0);
    CHECK((get(1) & 0x02) == 0);
    return status;
}

static unsigned command(uint8_t op, unsigned lun, unsigned sector, uint8_t len)
{
    uint8_t c[6] = {op, (uint8_t)((lun << 5) | (sector >> 16)),
                    (uint8_t)(sector >> 8), (uint8_t)sector, len, 0};

    send(c, 6);
    return 0;
}

static unsigned sense(uint8_t out[4])
{
    command(0x03, 0, 0, 4);
    for (int i = 0; i < 4; i++) {
        out[i] = get(0);
    }
    return finish();
}

static uint8_t image[64 * 256];

static int mem_read(void *ctx, uint64_t off, uint8_t *buf, size_t len)
{
    (void)ctx;
    if (off + len > sizeof(image)) {
        return -1;
    }
    memcpy(buf, image + off, len);
    return 0;
}

static int mem_write(void *ctx, uint64_t off, const uint8_t *buf, size_t len)
{
    (void)ctx;
    if (off + len > sizeof(image)) {
        return -1;
    }
    memcpy(image + off, buf, len);
    return 0;
}

int main(void)
{
    bus_scsi_t *s = bus_scsi_create();
    bus1m_device_t d;
    bus_scsi_backing_t b = {NULL, mem_read, mem_write, sizeof(image)};
    uint8_t sn[4];
    uint8_t dsc[33];

    bus = bus1m_create(BUS1M_WIDE);
    bus_scsi_device(s, &d);
    CHECK(bus1m_add(bus, &d) == 0);

    CHECK(bus_scsi_attach(s, 8, &b, NULL, 0, 1) == -1);
    CHECK(bus_scsi_attach(s, 0, &b, NULL, 0, 1) == 0);
    CHECK(bus_scsi_attach(s, 3, &b, dsc, 10, 1) == -1);
    CHECK(bus_scsi_units(s) == 1);

    /* Idle: REQ reads high, nothing else. */
    CHECK(get(1) == 0x20);

    /* TEST UNIT READY: a fitted unit is good, an empty one is not. */
    command(0x00, 0, 0, 0);
    CHECK((get(1) & 0xC2) == 0xC2);
    CHECK(finish() == 0);
    command(0x00, 1, 0, 0);
    CHECK(finish() == 2);
    CHECK(sense(sn) == 0 && sn[0] == 0x25 && (sn[1] >> 5) == 0);
    CHECK(sense(sn) == 0 && sn[0] == 0);

    /* An unknown command fails with "invalid command". */
    command(0x7E, 0, 0, 0);
    CHECK(finish() == 2);
    CHECK(sense(sn) == 0 && sn[0] == 0x20);

    /* INQUIRY answers for a missing unit too, as "not present". */
    command(0x12, 0, 0, 36);
    CHECK(get(0) == 0x00);
    for (int i = 1; i < 36; i++) {
        (void)get(0);
    }
    CHECK(finish() == 0);
    command(0x12, 4, 0, 5);
    CHECK(get(0) == 0x7F);
    for (int i = 1; i < 5; i++) {
        (void)get(0);
    }
    CHECK(finish() == 0);

    /* MODE SENSE returns a geometry derived from the size. */
    command(0x1A, 0, 0, 22);
    for (int i = 0; i < 22; i++) {
        dsc[i] = get(0);
    }
    CHECK(finish() == 0);
    CHECK(dsc[13] == 0 && dsc[14] == 1 && dsc[15] == 255);

    /* VERIFY(10) checks a sector is inside the image. */
    {
        uint8_t v[10] = {0x2F, 0, 0, 0, 0, 63, 0, 0, 1, 0};

        send(v, 10);
        CHECK(finish() == 0);
        v[5] = 64;
        send(v, 10);
        CHECK(finish() == 2);
        CHECK(sense(sn) == 0 && sn[0] == 0xA1 && sn[3] == 64);
    }

    /* TRANSLATE echoes the address back. */
    command(0x0F, 0, 0x01A5, 0);
    CHECK(get(0) == 0xA5 && get(0) == 0x01 && get(0) == 0x00 && get(0) == 0x00);
    CHECK(finish() == 0);

    /* The REQ interrupt follows the enable bit. */
    CHECK(!bus1m_irq(bus, 0));
    put(3, 1);
    command(0x00, 0, 0, 0);
    CHECK(bus1m_irq(bus, 0) && (get(1) & 0x10));
    (void)finish();
    put(3, 0);
    CHECK(!bus1m_irq(bus, 0));

    bus1m_destroy(bus);
    if (failures == 0) {
        printf("bus_scsi: all tests passed\n");
    }
    return failures != 0;
}
