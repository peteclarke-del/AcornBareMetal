#include "audio_ring.h"

void audio_ring_clear(audio_ring_t *ring)
{
    ring->head = 0;
    ring->count = 0;
}

void audio_ring_push(audio_ring_t *ring, int16_t sample)
{
    ring->samples[ring->head] = sample;
    ring->head = (ring->head + 1u) % AUDIO_RING_SIZE;
    if (ring->count < AUDIO_RING_SIZE)
    {
        ring->count++;
    }
}

size_t audio_ring_take(audio_ring_t *ring, int16_t *out, size_t cap)
{
    size_t n = ring->count < cap ? ring->count : cap;
    size_t tail = (ring->head + AUDIO_RING_SIZE - ring->count) % AUDIO_RING_SIZE;

    for (size_t i = 0; i < n; i++)
    {
        out[i] = ring->samples[(tail + i) % AUDIO_RING_SIZE];
    }
    ring->count -= n;
    return n;
}
