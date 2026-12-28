#include "sn76489.h"

#include <math.h>
#include <stdio.h>

#ifndef GOLDEN
#define GOLDEN 0x8a7c7e69e03d42e2ull
#endif

static int failures;
static int16_t buf[48000];

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void silence(sn76489_t *sn)
{
    for (int c = 0; c < 4; c++)
        sn76489_write(sn, (uint8_t)(0x90 | (c << 5) | 0x0F));
}

/* One second of output, read a field at a time, after 50 ms for the DC
 * blocker to settle. Returns the number of samples. */
static size_t second(sn76489_t *sn)
{
    size_t n = 0;

    sn76489_run(sn, SN76489_CLOCK / 20u);
    (void)sn76489_take(sn, buf, sizeof buf / sizeof buf[0]);
    for (int field = 0; field < 50; field++)
    {
        sn76489_run(sn, SN76489_CLOCK / 50u);
        n += sn76489_take(sn, buf + n, sizeof buf / sizeof buf[0] - n);
    }
    return n;
}

/* Rising edges: below zero, then up through +1000, so the low-pass
 * ringing after a narrow pulse is not counted as a second edge. */
static double frequency(size_t n)
{
    long first = -1, last = -1, crossings = 0;
    int armed = 0;

    for (size_t i = 0; i < n; i++)
        if (buf[i] < 0)
            armed = 1;
        else if (armed && buf[i] >= 1000)
        {
            armed = 0;
            if (first < 0)
                first = (long)i;
            last = (long)i;
            crossings++;
        }
    if (crossings < 2)
        return 0.0;
    return (double)(crossings - 1) * SN76489_RATE / (double)(last - first);
}

static double rms(size_t n)
{
    double sum = 0.0;
    for (size_t i = 0; i < n; i++)
        sum += (double)buf[i] * buf[i];
    return sqrt(sum / (double)n);
}

static void test_registers(void)
{
    sn76489_t sn;

    sn76489_reset(&sn);
    sn76489_write(&sn, 0x8C);
    sn76489_write(&sn, 0x11);
    CHECK(sn.period[0] == 0x11C);
    sn76489_write(&sn, 0xA3);
    CHECK(sn.period[1] == 0x003 && sn.period[0] == 0x11C);
    sn76489_write(&sn, 0x3F);
    CHECK(sn.period[1] == 0x3F3);
    sn76489_write(&sn, 0x95);
    CHECK(sn.volume[0] == 5);
    sn76489_write(&sn, 0x03);
    CHECK(sn.volume[0] == 3);
    sn76489_write(&sn, 0xE7);
    CHECK(sn.noise_control == 7 && sn.noise_rng == 0x4000);
    sn76489_write(&sn, 0xC8);
    sn76489_write(&sn, 0x04);
    CHECK(sn.period[2] == 0x048 && sn.period[3] == 0x048);
}

static void test_tone(void)
{
    sn76489_t sn;
    size_t n;

    sn76489_reset(&sn);
    silence(&sn);
    sn76489_write(&sn, 0x8C);
    sn76489_write(&sn, 0x11);
    sn76489_write(&sn, 0x90);
    n = second(&sn);
    CHECK(n == 48000);
    double f = frequency(n);
    CHECK(fabs(f - 125000.0 / 284.0) < 1.0);
    double full = rms(n);
    CHECK(full > 3500.0 && full < 4500.0);

    sn76489_write(&sn, 0x92);
    n = second(&sn);
    CHECK(fabs(rms(n) / full - pow(10.0, -0.2)) < 0.02);

    sn76489_write(&sn, 0x80);
    sn76489_write(&sn, 0x00);
    sn76489_write(&sn, 0x90);
    n = second(&sn);
    CHECK(fabs(frequency(n) - 125000.0 / 1024.0) < 0.5);

    sn76489_write(&sn, 0x9F);
    (void)second(&sn);
    n = second(&sn);
    CHECK(rms(n) < 1.0);
}

/* Periods 1 and 4 (125 kHz and 31 kHz) are above hearing; the low-pass
 * stops them aliasing into the 48 kHz output. */
static void test_ultrasonic(void)
{
    sn76489_t sn;
    size_t n;

    sn76489_reset(&sn);
    silence(&sn);
    sn76489_write(&sn, 0x81);
    sn76489_write(&sn, 0x00);
    sn76489_write(&sn, 0x90);
    (void)second(&sn);
    n = second(&sn);
    CHECK(rms(n) < 10.0);

    sn76489_write(&sn, 0x84);
    (void)second(&sn);
    n = second(&sn);
    CHECK(rms(n) < 30.0);
}

static void test_noise(void)
{
    sn76489_t sn;
    size_t n;

    sn76489_reset(&sn);
    silence(&sn);
    sn76489_write(&sn, 0xE0);
    sn76489_write(&sn, 0xF0);
    n = second(&sn);
    CHECK(fabs(frequency(n) - 250000.0 / (32.0 * 15.0)) < 2.0);

    sn76489_write(&sn, 0xE4);
    uint16_t prev = sn.noise_rng;
    long shifts = 0, ones = 0;
    int seen_zero = 0;
    while (shifts < 32767)
    {
        sn76489_run(&sn, 1);
        if (sn.noise_rng != prev)
        {
            prev = sn.noise_rng;
            shifts++;
            ones += prev & 1u;
            seen_zero |= prev == 0;
        }
    }
    CHECK(!seen_zero);
    CHECK(ones == 16384);
    CHECK(prev == 0x4000);
}

static void test_ring(void)
{
    sn76489_t sn;

    sn76489_reset(&sn);
    sn76489_run(&sn, 5000);
    CHECK(sn.ring.count == 960);
    sn76489_run(&sn, SN76489_CLOCK);
    CHECK(sn.ring.count == AUDIO_RING_SIZE);
    CHECK(sn76489_take(&sn, buf, 100) == 100);
    CHECK(sn.ring.count == AUDIO_RING_SIZE - 100);
}

/* A muted chip steps its counters in bulk. Any split of the same run
 * gives the same state and the same samples. */
static void test_muted_split(void)
{
    static const uint8_t setup[] = {0x80 | 0x05, 0x03, 0xA0 | 0x0D, 0x01,
                                    0xC0 | 0x0A, 0x02,       0xE0 | 0x05};
    static int16_t a[AUDIO_RING_SIZE], b[AUDIO_RING_SIZE];
    sn76489_t one, many;
    size_t na, nb;

    for (int pass = 0; pass < 2; pass++)
    {
        sn76489_reset(&one);
        sn76489_reset(&many);
        for (size_t i = 0; i < sizeof setup; i++)
        {
            sn76489_write(&one, setup[i]);
            sn76489_write(&many, setup[i]);
        }
        /* Let a sounding tone settle out of the filters first on pass 1. */
        if (pass == 1)
        {
            sn76489_run(&one, 3000);
            sn76489_run(&many, 3000);
            silence(&one);
            silence(&many);
        }
        else
        {
            silence(&one);
            silence(&many);
            sn76489_run(&one, 777);
            sn76489_run(&many, 777);
        }
        sn76489_run(&one, 60000);
        for (int i = 0; i < 60000 / 7; i++)
            sn76489_run(&many, 7);
        sn76489_run(&many, 60000 % 7);
        CHECK(one.phase == many.phase);
        CHECK(one.sum_count == many.sum_count);
        CHECK(one.dc_in == many.dc_in && one.dc_out == many.dc_out);
        CHECK(one.noise_rng == many.noise_rng);
        for (int c = 0; c < 4; c++)
            CHECK(one.counter[c] == many.counter[c] &&
                  one.output[c] == many.output[c]);
        na = sn76489_take(&one, a, AUDIO_RING_SIZE);
        nb = sn76489_take(&many, b, AUDIO_RING_SIZE);
        CHECK(na == nb);
        for (size_t i = 0; i < na && i < nb; i++)
            CHECK(a[i] == b[i]);
    }
}

/* Fixed pseudo-random register traffic and run lengths, hashed over the
 * samples and the chip state. The value was taken from the chip before the
 * muted-chip shortcuts, which stepped every tick. */
static uint32_t rnd_state = 12345u;

static uint32_t rnd(void)
{
    rnd_state ^= rnd_state << 13;
    rnd_state ^= rnd_state >> 17;
    rnd_state ^= rnd_state << 5;
    return rnd_state;
}

static void test_golden(void)
{
    sn76489_t sn;
    uint64_t h = 1469598113u;
    static int16_t out[4096];

    sn76489_reset(&sn);
    for (int i = 0; i < 4000; i++)
    {
        uint32_t r = rnd() % 10u;

        if (r < 2u)
            sn76489_write(&sn, (uint8_t)rnd());
        else if (r < 3u)
            silence(&sn);
        else if (r < 4u)
            sn76489_write(&sn, (uint8_t)(0x90u | (rnd() % 3u)));
        sn76489_run(&sn, rnd() % 7u == 0u ? rnd() % 40000u : rnd() % 900u);
        size_t n = sn76489_take(&sn, out, 4096);
        for (size_t k = 0; k < n; k++)
            h = (h * 1099511628211u) ^ (uint16_t)out[k];
        h ^= sn.phase + sn.sum_count * 3u + (uint32_t)sn.dc_in;
        h ^= sn.counter[0] + sn.counter[3] * 7u + sn.noise_rng;
    }
    CHECK(h == GOLDEN);
}

int main(void)
{
    test_registers();
    test_tone();
    test_ultrasonic();
    test_noise();
    test_ring();
    test_muted_split();
    test_golden();
    if (failures != 0)
    {
        printf("sn76489: %d failures\n", failures);
        return 1;
    }
    printf("sn76489: all tests passed\n");
    return 0;
}
