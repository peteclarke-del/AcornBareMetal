#ifndef TAPE_PCM_H
#define TAPE_PCM_H

/* Turns a stream of audio samples from a cassette recorder into the
 * transition times the cassette interface reads, in 16 MHz ticks.
 *
 * Any source that can produce mono 16 bit samples can feed it: a WAV file,
 * audio sent over the network, a Bluetooth link. Push samples, pop edges.
 * The decoder keeps a fixed amount of state, so the stream may be any
 * length.
 *
 * Method: two envelopes follow the highest and lowest recent samples and
 * their midpoint is the zero line, so level and DC offset do not matter. A
 * transition counts once the signal is a quarter of the span past the
 * midpoint, and its time is the last midpoint crossing before that, to a
 * 65536th of a sample. A span under 256 (of 32768) is silence. Polarity does
 * not matter. Speed error is passed on as it is: the receivers tolerate
 * about 5 percent. */

#include <stddef.h>
#include <stdint.h>

#define TAPE_PCM_QUEUE 64u
#define TAPE_PCM_MIN_RATE 8000u
#define TAPE_PCM_MAX_RATE 48000u

typedef struct
{
    uint32_t rate;
    uint32_t decay; /* envelope decay shift */
    int32_t hi, lo; /* envelopes, 8 fractional bits */
    int32_t prev;   /* previous sample minus midpoint, 8 fractional bits */
    int state;      /* -1, 0 (unknown) or +1: the side of the midpoint */
    int started;
    uint64_t index;   /* samples consumed */
    uint64_t crossed; /* last midpoint crossing, 16 fractional bits */
    int have_cross;
    uint64_t last_edge;
    uint64_t queue[TAPE_PCM_QUEUE];
    unsigned head, count;
    unsigned level;
} tape_pcm_t;

/* Returns 0, or -1 when the rate is outside 8 to 48 kHz. */
int tape_pcm_init(tape_pcm_t *p, uint32_t rate);
void tape_pcm_reset(tape_pcm_t *p);

/* Take samples until all are used or the edge queue fills. Returns how many
 * were used; pop edges and push the rest. */
size_t tape_pcm_push(tape_pcm_t *p, const int16_t *samples, size_t count);

/* The next edge, if one is ready. */
int tape_pcm_pop(tape_pcm_t *p, uint64_t *edge);
int tape_pcm_ready(const tape_pcm_t *p);

/* The signal span of the last samples, 0 (silent) to 255, for a level meter. */
unsigned tape_pcm_level(const tape_pcm_t *p);

#endif
