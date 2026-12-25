#ifndef CPU80186_HOST_H
#define CPU80186_HOST_H

#include <stdint.h>

/* How the simulator's run loop is bounded: exec86 runs cpu80186_left
 * instructions. */
extern int cpu80186_left;

#define tubeUseCycles(n)
#define tubeContinueRunning() (--cpu80186_left > 0)

/* The Tube registers, supplied by the second-processor wrapper. */
extern unsigned int copro_80186_tube_read(uint16_t addr);
extern void copro_80186_tube_write(uint16_t addr, uint8_t data);

#endif
