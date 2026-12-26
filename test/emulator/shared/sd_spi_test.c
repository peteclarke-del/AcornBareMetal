#include "sd_spi.h"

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

/* Send a byte and wait for it; returns what came back. */
static uint8_t exchange(sd_spi_t *s, uint8_t out, uint64_t *now)
{
    sd_spi_write_data(s, out, *now);
    *now += s->fast != 0u ? 4u : 64u;
    CHECK(sd_spi_read_status(s, *now, 1) == 0u);
    return sd_spi_read_data(s, *now, 1);
}

static void test_timing(void)
{
    sd_spi_t s;
    uint64_t now = 10;

    memset(&s, 0, sizeof s);
    CHECK(sd_spi_read_status(&s, now, 1) == 0u);
    sd_spi_write_data(&s, 0x55, now);
    CHECK(sd_spi_read_status(&s, now + 63u, 1) == 1u);
    CHECK(sd_spi_read_status(&s, now + 64u, 1) == 0u);
    CHECK(sd_spi_read_data(&s, now + 64u, 1) == 0xFFu); /* no card */

    sd_spi_write_status(&s, 1, now + 100u);
    sd_spi_write_data(&s, 0x55, now + 100u);
    CHECK(sd_spi_read_status(&s, now + 103u, 1) == 1u);
    CHECK(sd_spi_read_status(&s, now + 104u, 1) == 0u);
}

/* A peek never finishes the byte, so it cannot disturb the card. */
static void test_peek(void)
{
    sd_spi_t s;

    memset(&s, 0, sizeof s);
    sd_spi_write_data(&s, 0x12, 0);
    CHECK(sd_spi_read_data(&s, 1000, 0) == 0u);
    CHECK(s.busy == 1);
    CHECK(sd_spi_read_data(&s, 1000, 1) == 0xFFu);
}

static void test_card(void)
{
    static const uint8_t cmd0[6] = {0x40, 0, 0, 0, 0, 0x95};
    static const uint8_t cmd8[6] = {0x48, 0, 0, 1, 0xAA, 0x87};
    mmc_backing_t b = {NULL, mem_read, mem_write, sizeof image};
    sd_spi_t s;
    uint64_t now = 0;
    uint8_t r = 0xFF;

    memset(&s, 0, sizeof s);
    CHECK(sd_spi_attach_card(&s, &b, 1) == 0);
    for (int i = 0; i < 10; i++)
    {
        exchange(&s, 0xFF, &now);
    }
    for (int i = 0; i < 6; i++)
    {
        exchange(&s, cmd0[i], &now);
    }
    for (int i = 0; i < 8 && r == 0xFFu; i++)
    {
        r = exchange(&s, 0xFF, &now);
    }
    CHECK(r == 0x01u);
    for (int i = 0; i < 6; i++)
    {
        exchange(&s, cmd8[i], &now);
    }
    r = 0xFF;
    for (int i = 0; i < 8 && r == 0xFFu; i++)
    {
        r = exchange(&s, 0xFF, &now);
    }
    CHECK(r == 0x01u);

    /* A reset abandons the byte in flight. */
    sd_spi_write_data(&s, 0xFF, now);
    sd_spi_reset(&s);
    CHECK(sd_spi_read_status(&s, now, 1) == 0u);
    sd_spi_detach_card(&s);
    CHECK(s.card_attached == 0);
}

int main(void)
{
    test_timing();
    test_peek();
    test_card();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("sd_spi tests passed\n");
    return 0;
}
