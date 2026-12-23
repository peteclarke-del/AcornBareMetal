#ifndef AUDIO_RING_H
#define AUDIO_RING_H

/* Ring of mono signed 16-bit samples at 48 kHz that keeps the newest
 * AUDIO_RING_SIZE of them. A sound generator pushes samples as it makes
 * them and the front end takes them a field at a time. */

#include <stddef.h>
#include <stdint.h>

#define AUDIO_RATE 48000u
#define AUDIO_RING_SIZE 8192u

typedef struct
{
    int16_t samples[AUDIO_RING_SIZE];
    size_t head;
    size_t count;
} audio_ring_t;

void audio_ring_clear(audio_ring_t *ring);

/* Append one sample; the oldest is dropped when the ring is full. */
void audio_ring_push(audio_ring_t *ring, int16_t sample);

/* Move up to 'cap' of the oldest samples to 'out'. */
size_t audio_ring_take(audio_ring_t *ring, int16_t *out, size_t cap);

#endif
