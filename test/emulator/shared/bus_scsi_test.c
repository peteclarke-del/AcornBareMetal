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

/* A backing store that answers busy a few times before each sector. */
static unsigned busy_left;
static unsigned busy_each;

static int slow_read(void *ctx, uint64_t off, uint8_t *buf, size_t len)
{
    if (busy_left != 0u) {
        busy_left--;
        return BUS_SCSI_BUSY;
    }
    busy_left = busy_each;
    return mem_read(ctx, off, buf, len);
}

static int slow_write(void *ctx, uint64_t off, const uint8_t *buf, size_t len)
{
    if (busy_left != 0u) {
        busy_left--;
        return BUS_SCSI_BUSY;
    }
    busy_left = busy_each;
    return mem_write(ctx, off, buf, len);
}

static void test_transfers(bus_scsi_t *s)
{
    uint8_t sn[4];

    for (unsigned i = 0; i < sizeof(image); i++) {
        image[i] = (uint8_t)(i * 7 + (i >> 8));
    }
    /* READ(6) of three sectors streams them in order. */
    command(0x08, 0, 5, 3);
    for (unsigned i = 0; i < 3 * 256u; i++) {
        CHECK(get(0) == image[5 * 256u + i]);
    }
    CHECK(finish() == 0);
    /* The last sector reads; one past it does not. */
    command(0x08, 0, 63, 1);
    for (int i = 0; i < 256; i++) {
        (void)get(0);
    }
    CHECK(finish() == 0);
    command(0x08, 0, 63, 2);
    CHECK(finish() == 2);
    CHECK(sense(sn) == 0 && sn[0] == 0xA1 && sn[3] == 63);
    command(0x08, 0, 64, 1);
    CHECK(finish() == 2);
    (void)sense(sn);

    /* WRITE(6) of two sectors lands in the image and nothing else. */
    command(0x0A, 0, 10, 2);
    CHECK((get(1) & 0x60) == 0x20);
    for (unsigned i = 0; i < 512u; i++) {
        put(0, (uint8_t)(0xA0 ^ i));
    }
    CHECK(finish() == 0);
    CHECK(image[10 * 256] == 0xA0 && image[10 * 256 + 511] == (uint8_t)(0xA0 ^ 511));
    CHECK(image[9 * 256 + 255] == (uint8_t)((9 * 256 + 255) * 7 + 9));
    CHECK(image[12 * 256] == (uint8_t)(12 * 256 * 7 + 12));
    command(0x0A, 0, 63, 2);
    CHECK(finish() == 2);
    CHECK(sense(sn) == 0 && sn[0] == 0xA1);

    /* A busy backing holds REQ low until run() has the sector. */
    busy_each = 3;
    busy_left = 3;
    command(0x08, 1, 2, 2);
    CHECK((get(1) & 0x20) == 0);
    for (int n = 0; n < 3; n++) {
        bus1m_run(bus, 0);
    }
    CHECK((get(1) & 0x20) != 0);
    for (unsigned i = 0; i < 512u; i++) {
        if (i == 256u) {
            CHECK((get(1) & 0x20) == 0);
            for (int n = 0; n < 3; n++) {
                bus1m_run(bus, 0);
            }
        }
        CHECK(get(0) == image[2 * 256u + i]);
    }
    CHECK(finish() == 0);
    busy_left = 3;
    command(0x0A, 1, 20, 1);
    for (unsigned i = 0; i < 256u; i++) {
        put(0, (uint8_t)i);
    }
    CHECK((get(1) & 0x20) == 0);
    CHECK(image[20 * 256 + 1] != 1);
    for (int n = 0; n < 4; n++) {
        bus1m_run(bus, 0);
    }
    CHECK(finish() == 0);
    CHECK(image[20 * 256 + 1] == 1 && image[20 * 256 + 255] == 255);
    (void)s;
}

int main(void)
{
    bus_scsi_t *s = bus_scsi_create();
    bus1m_device_t d;
    bus_scsi_backing_t b = {NULL, mem_read, mem_write, sizeof(image), NULL};
    uint8_t sn[4];
    uint8_t dsc[33];

    bus = bus1m_create(BUS1M_WIDE);
    bus_scsi_device(s, &d);
    CHECK(bus1m_add(bus, &d) == 0);
    /* Nothing to run until a block is waiting on the backing. */
    CHECK(bus1m_due(bus, 100) == UINT64_MAX);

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

    /* Unit 1 is read-only and slow. */
    {
        bus_scsi_backing_t slow = {NULL, slow_read, slow_write, sizeof(image), NULL};

        CHECK(bus_scsi_attach(s, 1, &slow, NULL, 0, 1) == 0);
    }
    test_transfers(s);
    command(0x0A, 2, 0, 1);
    CHECK(finish() == 2);
    {
        bus_scsi_backing_t ro = {NULL, mem_read, NULL, sizeof(image), NULL};

        CHECK(bus_scsi_attach(s, 2, &ro, NULL, 0, 1) == 0);
    }
    command(0x0A, 2, 0, 1);
    CHECK(finish() == 2);
    CHECK(sense(sn) == 0 && sn[0] == 0xA7);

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
