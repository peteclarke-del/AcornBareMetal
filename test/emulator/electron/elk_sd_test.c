#include "elk_sd.h"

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

static uint8_t image[8192u + 3u * 204800u];

static int mem_read(void *ctx, uint64_t off, uint8_t *buf, size_t len)
{
    (void)ctx;
    memcpy(buf, image + off, len);
    return 0;
}

static int mem_write(void *ctx, uint64_t off, const uint8_t *buf, size_t len)
{
    (void)ctx;
    memcpy(image + off, buf, len);
    return 0;
}

/* Clock one byte through &FC71 and &FC72, most significant bit first. */
static uint8_t spi_byte(elk_sd_t *sd, uint8_t out)
{
    uint8_t in = 0;

    for (int bit = 7; bit >= 0; bit--)
    {
        uint8_t mosi = (uint8_t)((out >> bit) & 1u);
        uint8_t v = 0;

        elk_sd_write(sd, 0xFC71u, mosi, 0);
        elk_sd_write(sd, 0xFC71u, (uint8_t)(mosi | 2u), 0);
        CHECK(elk_sd_read(sd, 0xFC72u, 0, 1, &v) == 1);
        in = (uint8_t)((in << 1) | (v >> 7));
        elk_sd_write(sd, 0xFC71u, mosi, 0);
    }
    return in;
}

static uint8_t command(elk_sd_t *sd, const uint8_t *cmd)
{
    uint8_t r = 0xFF;

    for (int i = 0; i < 6; i++)
    {
        spi_byte(sd, cmd[i]);
    }
    for (int i = 0; i < 8 && r == 0xFF; i++)
    {
        r = spi_byte(sd, 0xFF);
    }
    return r;
}

static void test_card(void)
{
    static const uint8_t cmd0[6] = {0x40, 0, 0, 0, 0, 0x95};
    static const uint8_t cmd8[6] = {0x48, 0, 0, 1, 0xAA, 0x87};
    mmc_backing_t b = {NULL, mem_read, mem_write, sizeof image};
    elk_sd_t sd;
    uint8_t v = 0;

    elk_sd_init(&sd);
    CHECK(elk_sd_read(&sd, 0xFC72u, 0, 1, &v) == 0);   /* not fitted */
    sd.kind = ELK_SD_64;
    CHECK(elk_sd_read(&sd, 0xFC72u, 0, 1, &v) == 1 && v == 0x80u);
    CHECK(elk_sd_read(&sd, 0xFC71u, 0, 1, &v) == 0);
    CHECK(elk_sd_attach_card(&sd, &b, 1) == 0);
    for (int i = 0; i < 10; i++)
    {
        spi_byte(&sd, 0xFF);
    }
    CHECK(command(&sd, cmd0) == 0x01);
    CHECK(command(&sd, cmd8) == 0x01);
    elk_sd_detach_card(&sd);
    CHECK(elk_sd_read(&sd, 0xFC72u, 0, 1, &v) == 1 && v == 0x80u);
}

/* The byte engine: busy for 64 ticks at the slow clock and 4 at the fast
 * one, and the card's answer waits in &FC80. */
static void test_engine(void)
{
    static const uint8_t cmd0[6] = {0x40, 0, 0, 0, 0, 0x95};
    mmc_backing_t b = {NULL, mem_read, mem_write, sizeof image};
    elk_sd_t sd;
    uint64_t now = 100;
    uint8_t v = 0;
    uint8_t r = 0xFF;

    elk_sd_init(&sd);
    sd.kind = ELK_SD_128;
    CHECK(elk_sd_read(&sd, 0xFC83u, now, 1, &v) == 1 && v == 0x80u);
    CHECK(elk_sd_read(&sd, 0xFC72u, now, 1, &v) == 0);
    CHECK(elk_sd_attach_card(&sd, &b, 1) == 0);
    elk_sd_write(&sd, 0xFC80u, 0xFF, now);
    CHECK(elk_sd_read(&sd, 0xFC81u, now + 63u, 1, &v) == 1 && v == 1u);
    CHECK(elk_sd_read(&sd, 0xFC81u, now + 64u, 1, &v) == 1 && v == 0u);
    CHECK(elk_sd_read(&sd, 0xFC80u, now + 64u, 1, &v) == 1 && v == 0xFFu);
    elk_sd_write(&sd, 0xFC81u, 1, now);
    elk_sd_write(&sd, 0xFC80u, 0xFF, now);
    CHECK(elk_sd_read(&sd, 0xFC81u, now + 3u, 1, &v) == 1 && v == 1u);
    CHECK(elk_sd_read(&sd, 0xFC81u, now + 4u, 1, &v) == 1 && v == 0u);
    for (int i = 0; i < 10; i++)
    {
        now += 10u;
        elk_sd_write(&sd, 0xFC80u, 0xFF, now);
    }
    for (int i = 0; i < 6; i++)
    {
        now += 10u;
        elk_sd_write(&sd, 0xFC80u, cmd0[i], now);
    }
    for (int i = 0; i < 8 && r == 0xFF; i++)
    {
        now += 10u;
        elk_sd_write(&sd, 0xFC80u, 0xFF, now);
        now += 10u;
        CHECK(elk_sd_read(&sd, 0xFC80u, now, 1, &r) == 1);
    }
    CHECK(r == 0x01);
}

int main(void)
{
    test_card();
    test_engine();
    if (failures == 0)
    {
        printf("elk sd tests passed\n");
    }
    return failures != 0;
}
