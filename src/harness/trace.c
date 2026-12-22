#include "trace.h"

#include <string.h>

void bbc_trace_init(bbc_trace_ring_t *ring)
{
    if (ring == NULL) {
        return;
    }
    memset(ring, 0, sizeof(*ring));
}

void bbc_trace_add(bbc_trace_ring_t *ring, bbc_trace_event_t event)
{
    if (ring == NULL) {
        return;
    }
    ring->events[ring->head] = event;
    ring->head = (ring->head + 1u) % BBC_TRACE_CAPACITY;
    if (ring->count < BBC_TRACE_CAPACITY) {
        ring->count++;
    }
}

size_t bbc_trace_last(const bbc_trace_ring_t *ring, bbc_trace_event_t *out,
                      size_t max_events)
{
    size_t n;
    size_t start;

    if (ring == NULL || out == NULL || max_events == 0 || ring->count == 0) {
        return 0;
    }

    n = ring->count < max_events ? ring->count : max_events;
    start = (ring->head + BBC_TRACE_CAPACITY - n) % BBC_TRACE_CAPACITY;

    for (size_t i = 0; i < n; i++) {
        out[i] = ring->events[(start + i) % BBC_TRACE_CAPACITY];
    }
    return n;
}
