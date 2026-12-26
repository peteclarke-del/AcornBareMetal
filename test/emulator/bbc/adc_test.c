#include "bbc_adc.h"

#include <stdio.h>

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

static void test_idle(void)
{
    bbc_adc_t a;

    bbc_adc_init(&a);
    CHECK(bbc_adc_read(&a, 0) == 0x40);
    CHECK(bbc_adc_read(&a, 3) == 0x40);
    CHECK(a.cb1 == 0);
    CHECK(a.done == BBC_ADC_IDLE);
}

static void test_8bit_timing(void)
{
    bbc_adc_t a;

    bbc_adc_init(&a);
    bbc_adc_write(&a, 0, 0x01, 1000);
    CHECK(bbc_adc_read(&a, 0) == 0x81);
    CHECK(a.cb1 == 1);
    CHECK(a.done == 1000 + BBC_ADC_CYCLES_8BIT);
    bbc_adc_run(&a, 1000 + BBC_ADC_CYCLES_8BIT - 1);
    CHECK((bbc_adc_read(&a, 0) & 0x80) != 0);
    bbc_adc_run(&a, 1000 + BBC_ADC_CYCLES_8BIT);
    CHECK((bbc_adc_read(&a, 0) & 0xC0) == 0x40);
    CHECK((bbc_adc_read(&a, 0) & 3) == 1);
    CHECK(a.cb1 == 0);
    CHECK(a.done == BBC_ADC_IDLE);
    /* Centre is 0x8000, here truncated to 8 bits. */
    CHECK(bbc_adc_read(&a, 1) == 0x80);
    CHECK(bbc_adc_read(&a, 2) == 0x00);
}

static void test_12bit_timing(void)
{
    bbc_adc_t a;

    bbc_adc_init(&a);
    bbc_adc_write(&a, 0, 0x08 | 2, 0);
    CHECK(a.done == BBC_ADC_CYCLES_12BIT);
    bbc_adc_run(&a, BBC_ADC_CYCLES_12BIT);
    CHECK(bbc_adc_read(&a, 1) == 0x80);
    CHECK(bbc_adc_read(&a, 2) == 0x00);
    CHECK((bbc_adc_read(&a, 0) & 0x0F) == 0x0A);
}

static void test_values(void)
{
    bbc_adc_t a;
    joy_stick_t s = { 32767, -32768, 0 };

    bbc_adc_init(&a);
    bbc_adc_set_stick(&a, 0, &s);
    bbc_adc_write(&a, 0, 0x08, 0);
    bbc_adc_run(&a, BBC_ADC_CYCLES_12BIT);
    CHECK(bbc_adc_read(&a, 1) == 0xFF);
    CHECK(bbc_adc_read(&a, 2) == 0xF0);
    CHECK((bbc_adc_read(&a, 0) & 0x30) == 0x30);
    bbc_adc_write(&a, 0, 0x08 | 1, 0);
    bbc_adc_run(&a, BBC_ADC_CYCLES_12BIT);
    CHECK(bbc_adc_read(&a, 1) == 0x00);
    CHECK(bbc_adc_read(&a, 2) == 0x00);
    CHECK((bbc_adc_read(&a, 0) & 0x30) == 0x00);
    /* The second stick has its own channels and the first is unaffected. */
    s.x = 0;
    s.y = 0;
    bbc_adc_set_stick(&a, 1, &s);
    bbc_adc_write(&a, 0, 0x08 | 3, 0);
    bbc_adc_run(&a, BBC_ADC_CYCLES_12BIT);
    CHECK(bbc_adc_read(&a, 1) == 0x80);
    bbc_adc_set_stick(&a, 2, &s);
}

static void test_restart_and_mirror(void)
{
    bbc_adc_t a;

    bbc_adc_init(&a);
    bbc_adc_write(&a, 0, 0x08, 0);
    bbc_adc_write(&a, 0, 0x00, 5000);
    CHECK(a.done == 5000 + BBC_ADC_CYCLES_8BIT);
    /* Writes to the other registers do nothing. */
    bbc_adc_write(&a, 1, 0xFF, 6000);
    bbc_adc_write(&a, 3, 0xFF, 6000);
    CHECK(a.done == 5000 + BBC_ADC_CYCLES_8BIT);
    CHECK(bbc_adc_read(&a, 4) == bbc_adc_read(&a, 0));
}

int main(void)
{
    test_idle();
    test_8bit_timing();
    test_12bit_timing();
    test_values();
    test_restart_and_mirror();
    if (failures != 0)
    {
        printf("adc test: %d failure(s)\n", failures);
        return 1;
    }
    printf("adc test: ok\n");
    return 0;
}
