#include "bus_beebsid.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define FRAMES 960u

static uint64_t clock_now;

static void sid_set(bus1m_t *b, unsigned reg, uint8_t v, uint64_t at)
{
    bus1m_write(b, (uint16_t)(BUS_BEEBSID_BASE + reg), v, at);
}

/* The field's audio, taken once the field has run. */
static void field(bus1m_t *b, int32_t *lr)
{
    memset(lr, 0, 2u * FRAMES * sizeof *lr);
    bus1m_audio(b, lr, FRAMES);
    clock_now += 40000u;
}

/* How much the signal moves; a SID at rest holds a steady level. */
static long energy(const int32_t *lr, unsigned from, unsigned to)
{
    long sum = 0;

    for (unsigned f = from + 1u; f < to; f++) {
        int32_t step = lr[2u * f] - lr[2u * (f - 1u)];

        sum += step < 0 ? -step : step;
    }
    return sum;
}

int main(void)
{
    bus1m_t *b = bus1m_create(BUS1M_WIDE);
    bus_beebsid_t *s = bus_beebsid_create();
    bus1m_device_t d;
    static int32_t lr[2u * FRAMES];
    uint8_t v = 0;
    long sustained;

    CHECK(s != NULL);
    bus_beebsid_device(s, &d);
    CHECK(bus1m_add(b, &d) == 0 && bus1m_has_audio(b));
    CHECK(bus1m_due(b, 100) == UINT64_MAX);
    CHECK(bus1m_due(b, 100) == UINT64_MAX);
    CHECK(bus1m_read(b, 0xFC20u, 0, 1, &v) == 1);

    /* Silent until a voice is gated. */
    field(b, lr);
    CHECK(energy(lr, 0, FRAMES) == 0);

    /* Voice 1, triangle, full sustain, volume 15. */
    sid_set(b, 24, 0x0F, clock_now + 100);
    sid_set(b, 5, 0x00, clock_now + 100);
    sid_set(b, 6, 0xF0, clock_now + 100);
    sid_set(b, 1, 0x20, clock_now + 100);
    sid_set(b, 4, 0x11, clock_now + 100);
    field(b, lr);
    CHECK(energy(lr, 0, FRAMES) > 0);
    field(b, lr);
    sustained = energy(lr, 0, FRAMES);
    CHECK(sustained > 100000);
    CHECK(lr[0] == lr[1]);

    /* Gate off half way through the field: the release takes it quiet. */
    sid_set(b, 6, 0xF0, clock_now + 20000);
    sid_set(b, 4, 0x10, clock_now + 20000);
    field(b, lr);
    CHECK(energy(lr, 0, 400) > 50000);
    field(b, lr);
    field(b, lr);
    CHECK(energy(lr, 0, FRAMES) < sustained / 20);

    bus1m_destroy(b);
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("bus_beebsid: ok");
    return 0;
}
