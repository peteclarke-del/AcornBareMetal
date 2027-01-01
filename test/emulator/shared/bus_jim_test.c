#include "bus_jim.h"

#include <stdio.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void)
{
    bus1m_t *b = bus1m_create(BUS1M_WIDE);
    bus_jim_t *j;
    bus1m_device_t d;
    uint8_t v = 0;

    CHECK(bus_jim_create(0) == NULL);
    CHECK(bus_jim_create(BUS_JIM_MAX_MB + 1) == NULL);
    j = bus_jim_create(2);
    CHECK(j != NULL && bus_jim_size_mb(j) == 2);
    bus_jim_device(j, &d);
    CHECK(d.jim_hi == 0x1FFFu);
    CHECK(bus1m_add(b, &d) == 0);
    CHECK(bus1m_due(b, 100) == UINT64_MAX);
    CHECK(bus1m_due(b, 100) == UINT64_MAX);

    /* Every page keeps its own 256 bytes. */
    for (unsigned page = 0; page < 0x2000u; page += 0x7f) {
        bus1m_write(b, 0xFCFEu, (uint8_t)(page >> 8), 0);
        bus1m_write(b, 0xFCFFu, (uint8_t)page, 0);
        bus1m_write(b, 0xFD10u, (uint8_t)(page ^ 0x5a), 0);
    }
    for (unsigned page = 0; page < 0x2000u; page += 0x7f) {
        bus1m_write(b, 0xFCFEu, (uint8_t)(page >> 8), 0);
        bus1m_write(b, 0xFCFFu, (uint8_t)page, 0);
        CHECK(bus1m_read(b, 0xFD10u, 0, 1, &v) == 1 && v == (uint8_t)(page ^ 0x5a));
        CHECK(bus1m_read(b, 0xFD11u, 0, 1, &v) == 1 && v == 0);
    }

    /* Above the fitted size nothing answers. */
    bus1m_write(b, 0xFCFEu, 0x20, 0);
    bus1m_write(b, 0xFCFFu, 0x00, 0);
    CHECK(bus1m_read(b, 0xFD00u, 0, 1, &v) == 0);

    bus1m_destroy(b);
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("bus_jim: ok");
    return 0;
}
