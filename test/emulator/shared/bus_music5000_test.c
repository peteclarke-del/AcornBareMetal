#include "bus_music5000.h"
#include "bus_jim.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define FRAMES 960u

static void jim_write(bus1m_t *b, unsigned page, unsigned off, uint8_t v,
                      uint64_t now)
{
    bus1m_write(b, 0xFCFEu, (uint8_t)(page >> 8), now);
    bus1m_write(b, 0xFCFFu, (uint8_t)page, now);
    bus1m_write(b, (uint16_t)(0xFD00u + off), v, now);
}

static uint8_t jim_read(bus1m_t *b, unsigned page, unsigned off)
{
    uint8_t v = 0xEE;

    bus1m_write(b, 0xFCFEu, (uint8_t)(page >> 8), 0);
    bus1m_write(b, 0xFCFFu, (uint8_t)page, 0);
    (void)bus1m_read(b, (uint16_t)(0xFD00u + off), 0, 1, &v);
    return v;
}

/* Waveform 0 as a square wave, then channel 0 at a high pitch. */
static void tone(bus1m_t *b, uint8_t amp, uint8_t pan, uint64_t now)
{
    for (unsigned a = 0; a < 128u; a++) {
        jim_write(b, 0x30u + (a >> 8), a, a < 64u ? 0x40 : 0xC0, now);
    }
    jim_write(b, 0x3E, 0x20, 0x10, now);  /* frequency high byte */
    jim_write(b, 0x3E, 0x50, 0x00, now);  /* waveform 0 */
    jim_write(b, 0x3E, 0x70, pan, now);
    jim_write(b, 0x3E, 0x60, amp, now);
}

/* Time at the start of the field being run, in host cycles. */
static uint64_t clock;

/* The field's audio, taken as the machine does once the field has run. */
static void field(bus1m_t *b, int32_t *lr)
{
    memset(lr, 0, 2u * FRAMES * sizeof *lr);
    bus1m_audio(b, lr, FRAMES);
    clock += 40000u;
}

static void count(const int32_t *lr, unsigned from, unsigned to, int *left,
                  int *right)
{
    *left = *right = 0;
    for (unsigned f = from; f < to; f++) {
        *left += lr[2u * f] != 0;
        *right += lr[2u * f + 1u] != 0;
    }
}

int main(void)
{
    bus1m_t *b = bus1m_create(BUS1M_WIDE);
    bus_music5000_t *m = bus_music5000_create(5);
    bus_jim_t *j = bus_jim_create(1);
    bus1m_device_t d, dj;
    static int32_t lr[2u * FRAMES];
    int l, r;

    bus_music5000_device(m, &d);
    bus_jim_device(j, &dj);
    CHECK(bus1m_add(b, &dj) == 0 && bus1m_add(b, &d) == 1);
    CHECK(bus1m_has_audio(b));

    /* Registers read back, and JIM RAM does not see the pages. */
    jim_write(b, 0x3E, 0x60, 0x42, 1000);
    CHECK(jim_read(b, 0x3E, 0x60) == 0x42);
    CHECK(jim_read(b, 0x40, 0x60) == 0);

    /* Nothing sounds at rest. */
    jim_write(b, 0x3E, 0x60, 0x00, 2000);
    field(b, lr);
    count(lr, 0, FRAMES, &l, &r);
    CHECK(l == 0 && r == 0);

    /* A note panned hard left reaches only the left channel. The writes
     * land at the end of the field they were made in, so it sounds in the
     * next. */
    tone(b, 0x50, 8, clock + 39990u);
    field(b, lr);
    count(lr, 0, FRAMES, &l, &r);
    CHECK(l == 0 && r == 0);
    field(b, lr);
    count(lr, 0, FRAMES, &l, &r);
    CHECK(l > (int)FRAMES / 2 && r == 0);
    {
        int pos = 0, neg = 0;

        for (unsigned f = 0; f < FRAMES; f++) {
            pos += lr[2u * f] > 0;
            neg += lr[2u * f] < 0;
        }
        CHECK(pos > 100 && neg > 100);
    }

    /* A write made half way through the field takes effect there. */
    jim_write(b, 0x3E, 0x60, 0x00, clock + 20000u);
    field(b, lr);
    count(lr, 0, 400, &l, &r);
    CHECK(l > 300);
    count(lr, 600, FRAMES, &l, &r);
    CHECK(l == 0);

    /* Right only. */
    tone(b, 0x50, 0, clock + 39990u);
    field(b, lr);
    field(b, lr);
    count(lr, 0, FRAMES, &l, &r);
    CHECK(l == 0 && r > (int)FRAMES / 2);

    bus1m_destroy(b);
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("bus_music5000: ok");
    return 0;
}
