#include "sdcard.h"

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

typedef struct
{
    sdcard_t card;
} rig_t;

static void rig_init(rig_t *r)
{
    sdcard_dev_t dev;

    memset(&dev, 0, sizeof dev);
    dev.blocks = 1024;
    sdcard_init(&r->card, &dev);
}

/* One clock as MMFS produces it: SCLK low, then high with MOSI held. */
static int xfer_bit(sdcard_t *c, int mosi)
{
    sdcard_clock(c, 0, mosi);
    return sdcard_clock(c, 1, mosi);
}

static uint8_t xfer(sdcard_t *c, uint8_t out)
{
    uint8_t in = 0;

    for (int i = 7; i >= 0; i--)
        in = (uint8_t)((in << 1) | xfer_bit(c, (out >> i) & 1));
    return in;
}

static uint8_t rd(sdcard_t *c)
{
    return xfer(c, 0xFF);
}

static void send_cmd(sdcard_t *c, unsigned idx, uint32_t arg, uint8_t crc)
{
    xfer(c, (uint8_t)(0x40 | idx));
    xfer(c, (uint8_t)(arg >> 24));
    xfer(c, (uint8_t)(arg >> 16));
    xfer(c, (uint8_t)(arg >> 8));
    xfer(c, (uint8_t)arg);
    xfer(c, crc);
}

/* waitresp_up: poll one bit at a time for the start bit, then 7 more. */
static int wait_r1(sdcard_t *c)
{
    for (int i = 0; i < 255; i++)
    {
        if (!xfer_bit(c, 1))
        {
            uint8_t v = 0;

            for (int b = 0; b < 7; b++)
                v = (uint8_t)((v << 1) | xfer_bit(c, 1));
            return v;
        }
    }
    return -1;
}

static int cmd(sdcard_t *c, unsigned idx, uint32_t arg)
{
    send_cmd(c, idx, arg, 0xFF);
    return wait_r1(c);
}

static int acmd41(sdcard_t *c)
{
    cmd(c, 55, 0);
    return cmd(c, 41, 0x40000000);
}

static void init_card(sdcard_t *c)
{
    for (int i = 0; i < 10; i++)
        xfer(c, 0xFF);
    CHECK(cmd(c, 0, 0) == 0x01);
    CHECK(cmd(c, 8, 0x1AA) == 0x01);
    CHECK(rd(c) == 0x00 && rd(c) == 0x00 && rd(c) == 0x01 && rd(c) == 0xAA);
    CHECK(acmd41(c) == 0x01);
    CHECK(acmd41(c) == 0x00);
    CHECK(cmd(c, 58, 0) == 0x00);
    CHECK(rd(c) == 0xC0);
    rd(c);
    rd(c);
    rd(c);
    CHECK(cmd(c, 16, 512) == 0x00);
}

static void test_init_and_reads(void)
{
    rig_t r;
    sdcard_t *c;

    rig_init(&r);
    c = &r.card;

    /* Not yet initialised. */
    for (int i = 0; i < 10; i++)
        xfer(c, 0xFF);
    CHECK(cmd(c, 0, 0) == 0x01);
    CHECK(cmd(c, 1, 0) == 0x05);
    CHECK(cmd(c, 16, 512) == 0x05);
    init_card(c);

    CHECK(cmd(c, 2, 0) == 0x04);
    CHECK(cmd(c, 16, 256) == 0x40);
}

int main(void)
{
    test_init_and_reads();

    if (failures)
    {
        printf("sdcard: %d failure(s)\n", failures);
        return 1;
    }
    printf("sdcard: all tests passed\n");
    return 0;
}
