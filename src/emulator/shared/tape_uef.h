#ifndef TAPE_UEF_H
#define TAPE_UEF_H

/* UEF tape images (specification version 0.10) as a lazy edge generator.
 * Chunks are read in place and turned into 16 MHz transition times one at a
 * time, with a fractional tick carried so long tapes do not drift. The
 * receivers only look at the intervals between edges, so the line level is
 * not tracked and gaps simply move the clock on.
 *
 * Handled: data (&0100, &0102, &0104), carrier (&0110, &0111), gaps (&0112,
 * &0116), base frequency (&0113), data baud (&0117) and security cycles
 * (&0114). Chunks that describe the tape rather than its signal (origin,
 * target machine, position marker, tape set and side) are ignored. Any other
 * chunk is skipped and its id kept in notes. */

#include <stddef.h>
#include <stdint.h>

#define TAPE_UEF_MAX_NOTES 16

typedef struct
{
    const uint8_t *data;
    size_t end;  /* end of the last whole chunk */
    size_t pos;  /* start of the next chunk */
    size_t body; /* current chunk body */
    size_t clen;
    size_t cpos;
    uint16_t id;
    int mode;

    uint64_t ticks;
    uint32_t frac;
    uint32_t tick_int;
    uint32_t tick_frac;
    unsigned baud;

    uint32_t run_left;
    uint32_t run_q;

    uint8_t frame[24];
    unsigned frame_n;
    unsigned frame_i;
    unsigned data_bits;
    int parity; /* 0 none, 1 even, 2 odd */
    unsigned stop_bits;
    int extra_wave;
    uint32_t tail_tone;
    uint64_t bit_i;
    uint64_t bit_n;
    int sec_first_pulse;
    int sec_last_pulse;

    unsigned blocks;
    unsigned blocks_total;
    uint16_t notes[TAPE_UEF_MAX_NOTES];
    unsigned note_count;
    int truncated;
} tape_uef_t;

/* True when the data starts with the UEF signature. */
int tape_uef_check(const uint8_t *data, size_t size);

/* Index the chunks of a UEF held in data (which must outlive g). Returns 0, or
 * -1 for a bad header. A trailing partial chunk is dropped. */
int tape_uef_init(tape_uef_t *g, const uint8_t *data, size_t size);

void tape_uef_rewind(tape_uef_t *g);

/* Produce the next transition time. Returns 0 at the end of the tape. */
int tape_uef_next(tape_uef_t *g, uint64_t *edge);

#endif
