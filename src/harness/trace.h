#ifndef BBC_TRACE_H
#define BBC_TRACE_H

#include <stddef.h>
#include <stdint.h>

#define BBC_TRACE_CAPACITY 256u

typedef struct {
    uint64_t tick;
    uint16_t pc;
    uint16_t address;
    uint8_t data;
    uint8_t flags;
} bbc_trace_event_t;

typedef struct {
    bbc_trace_event_t events[BBC_TRACE_CAPACITY];
    size_t head;
    size_t count;
} bbc_trace_ring_t;

void bbc_trace_init(bbc_trace_ring_t *ring);
void bbc_trace_add(bbc_trace_ring_t *ring, bbc_trace_event_t event);
size_t bbc_trace_last(const bbc_trace_ring_t *ring, bbc_trace_event_t *out,
                      size_t max_events);

#endif
