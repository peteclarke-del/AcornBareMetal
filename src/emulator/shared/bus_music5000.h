#ifndef BUS_MUSIC5000_H
#define BUS_MUSIC5000_H

#include "bus1m.h"

/* The Hybrid Music 5000: a 16 channel wavetable synthesiser whose waveform and
 * register RAM is in JIM pages &30 to &3F. The device answers those pages
 * ahead of JIM RAM. Registers are at &3E00 onwards. */

#define BUS_MUSIC5000_PAGE_LO 0x30u
#define BUS_MUSIC5000_PAGE_HI 0x3Fu

/* The host's output rate, and the hardware's own. */
#define BUS_MUSIC5000_RATE 48000u

typedef struct bus_music5000 bus_music5000_t;

/* gain is a multiplier on the 21-bit mix; 5 is the Pi1MHz default. */
bus_music5000_t *bus_music5000_create(unsigned gain);
void bus_music5000_destroy(bus_music5000_t *m);

/* The registry entry; destroying the registry destroys m. */
void bus_music5000_device(bus_music5000_t *m, bus1m_device_t *out);

#endif
