#include "elk_ap5.h"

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

static void test_timer(void)
{
    elk_ap5_t a;

    elk_ap5_init(&a);
    elk_ap5_write(&a, 0xE, 0xC0);       /* enable T1 */
    elk_ap5_write(&a, 0x4, 10);
    elk_ap5_write(&a, 0x5, 0);          /* start: 10 cycles */
    elk_ap5_run(&a, 2u * 9u);
    CHECK(elk_ap5_irq(&a) == 0);
    elk_ap5_run(&a, 2u * 11u);
    CHECK(elk_ap5_irq(&a) == 1);
    CHECK((elk_ap5_read(&a, 0xD, 1) & 0xC0u) == 0xC0u);
    elk_ap5_read(&a, 0x4, 1);           /* reading T1 low clears it */
    CHECK(elk_ap5_irq(&a) == 0);
}

static void test_ports(void)
{
    elk_ap5_t a;

    elk_ap5_init(&a);
    elk_ap5_write(&a, 0x3, 0xFF);
    elk_ap5_write(&a, 0x1, 0x5A);
    CHECK(elk_ap5_read(&a, 0x1, 1) == 0x5A);
    elk_ap5_write(&a, 0x2, 0x01);
    elk_ap5_write(&a, 0x0, 0x01);
    CHECK((elk_ap5_read(&a, 0x0, 1) & 0x01u) == 0x01u);
}

/* Clock one byte out of PB0 with PB1 and read MISO through the shift
 * register in external clock mode. */
static uint8_t spi_byte(elk_ap5_t *a, uint8_t out)
{
    int bit;

    elk_ap5_read(a, 0xA, 1);
    for (bit = 7; bit >= 0; bit--)
    {
        uint8_t mosi = (uint8_t)((out >> bit) & 1u);

        elk_ap5_write(a, 0x0, mosi);
        elk_ap5_write(a, 0x0, (uint8_t)(mosi | 2u));
    }
    CHECK((elk_ap5_read(a, 0xD, 0) & 0x04u) != 0u);
    return elk_ap5_read(a, 0xA, 1);
}

static void test_card(void)
{
    static const uint8_t cmd0[6] = {0x40, 0, 0, 0, 0, 0x95};
    mmc_backing_t b = {NULL, mem_read, mem_write, sizeof image};
    elk_ap5_t a;
    uint8_t r = 0xFF;
    int i;

    elk_ap5_init(&a);
    CHECK(elk_ap5_attach_card(&a, &b, 1) == 0);
    elk_ap5_write(&a, 0x2, 0x03);       /* PB0 and PB1 outputs */
    elk_ap5_write(&a, 0xB, 0x0C);       /* shift in on CB1 */
    elk_ap5_write(&a, 0x0, 0x03);
    for (i = 0; i < 10; i++)
    {
        spi_byte(&a, 0xFF);
    }
    for (i = 0; i < 6; i++)
    {
        spi_byte(&a, cmd0[i]);
    }
    for (i = 0; i < 8 && r == 0xFF; i++)
    {
        r = spi_byte(&a, 0xFF);
    }
    CHECK(r == 0x01);
}

int main(void)
{
    test_timer();
    test_ports();
    test_card();
    if (failures == 0)
    {
        printf("elk ap5 tests passed\n");
    }
    return failures != 0;
}
