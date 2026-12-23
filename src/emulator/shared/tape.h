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

/* A growing list of recorded transition times. */
typedef struct
{
    uint64_t *v;
    size_t count;
    size_t cap;
} tape_edges_t;

/* Append a transition; the list is unchanged when out of memory. */
void tape_edges_push(tape_edges_t *list, uint64_t tick);
void tape_edges_free(tape_edges_t *list);

#endif
