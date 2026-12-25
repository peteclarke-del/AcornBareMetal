#ifndef BUS_BEEBSID_H
#define BUS_BEEBSID_H

#include "bus1m.h"

/* BeebSID: a SID chip on the 1 MHz bus at &FC20 to &FC3F, played by the
 * FastSID model. Registers 0 to 24 are write-only here, as on the card. */

#define BUS_BEEBSID_BASE 0xFC20u
#define BUS_BEEBSID_RATE 48000u

typedef struct bus_beebsid bus_beebsid_t;

bus_beebsid_t *bus_beebsid_create(void);
void bus_beebsid_destroy(bus_beebsid_t *s);

/* The registry entry; destroying the registry destroys s. FastSID keeps its
 * clock in a global, so one BeebSID exists at a time. */
void bus_beebsid_device(bus_beebsid_t *s, bus1m_device_t *out);

#endif
