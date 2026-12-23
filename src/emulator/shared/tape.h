#ifndef TAPE_H
#define TAPE_H

/* Cassette images as edge lists. The text format is "BBC-CASSETTE-CAPTURE
 * 1": header lines, then one "<tick> <level>" line per transition, with
 * ticks counted at 16 MHz. Only the transition times matter. */

#include <stddef.h>
#include <stdint.h>

#define TAPE_CLOCK_HZ 16000000u

/* Parse a capture into a malloc'd array of transition times. Returns 0, or
 * -1 when out of memory. */
int tape_parse_edges(const uint8_t *data, size_t size, uint64_t **out_edges,
                     size_t *out_count);

#endif
