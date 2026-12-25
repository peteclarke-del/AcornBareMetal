#ifndef TAPE_WRITE_H
#define TAPE_WRITE_H

/* Records what a machine sends to the cassette port as UEF chunks. The
 * machines call it where they already know the frame being sent, so the file
 * holds bytes and carrier rather than a waveform to be decoded again.
 *
 * 8N1 frames become implicit data (&0100), any other format defined data
 * (&0104). Idle cells are carrier (&0110). A change of baud is a &0117 chunk,
 * and the first chunk after a clear always states the baud, so the chunks
 * can be appended to any UEF. */

#include <stddef.h>
#include <stdint.h>

typedef struct
{
    uint8_t *buf;
    size_t len;
    size_t cap;

    int run; /* 0 none, 1 frames, 2 carrier */
    uint8_t body[4096];
    size_t body_len;
    unsigned data_bits;
    int parity; /* 0 none, 1 even, 2 odd */
    unsigned stop_bits;
    uint32_t tone_cycles;

    unsigned baud;
    unsigned emitted_baud;
    int has_frames;
    int failed;
} tape_writer_t;

void tape_writer_init(tape_writer_t *w);
void tape_writer_free(tape_writer_t *w);

/* Forget everything recorded. */
void tape_writer_clear(tape_writer_t *w);

/* The baud (300 or 1200) of the cells that follow. */
void tape_writer_baud(tape_writer_t *w, unsigned baud);

/* One packet: the data bits of value, with parity (0 none, 1 even, 2 odd)
 * and the number of stop bits. */
void tape_writer_frame(tape_writer_t *w, unsigned value, unsigned data_bits,
                       int parity, unsigned stop_bits);

/* Bit cells of unmodulated carrier. */
void tape_writer_idle(tape_writer_t *w, unsigned cells);

/* The motor stopped: close the open chunk. A recording of carrier alone is
 * dropped. */
void tape_writer_stop(tape_writer_t *w);

/* The finished chunks, NULL when there are none or memory ran out. */
const uint8_t *tape_writer_chunks(const tape_writer_t *w, size_t *len);

#endif
