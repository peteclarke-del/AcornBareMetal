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

        elk_sd_write(sd, 0xFC71u, mosi);
        elk_sd_write(sd, 0xFC71u, (uint8_t)(mosi | 2u));
        CHECK(elk_sd_read(sd, 0xFC72u, &v) == 1);
        in = (uint8_t)((in << 1) | (v >> 7));
        elk_sd_write(sd, 0xFC71u, mosi);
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
    CHECK(elk_sd_read(&sd, 0xFC72u, &v) == 0);   /* not fitted */
    sd.kind = ELK_SD_64;
    CHECK(elk_sd_read(&sd, 0xFC72u, &v) == 1 && v == 0x80u);
    CHECK(elk_sd_read(&sd, 0xFC71u, &v) == 0);
    CHECK(elk_sd_attach_card(&sd, &b, 1) == 0);
    for (int i = 0; i < 10; i++)
    {
        spi_byte(&sd, 0xFF);
    }
    CHECK(command(&sd, cmd0) == 0x01);
    CHECK(command(&sd, cmd8) == 0x01);
    elk_sd_detach_card(&sd);
    CHECK(elk_sd_read(&sd, 0xFC72u, &v) == 1 && v == 0x80u);
}

int main(void)
{
    test_card();
    if (failures == 0)
    {
        printf("elk sd tests passed\n");
    }
    return failures != 0;
}
