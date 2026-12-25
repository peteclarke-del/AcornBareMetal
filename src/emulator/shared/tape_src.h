#ifndef TAPE_SRC_H
#define TAPE_SRC_H

/* A tape as a stream of transition times in 16 MHz ticks, produced in order
 * and on demand. The machines peek the next edge and advance past it once
 * their clock reaches it, so a tape never has to be held as an edge list. */

#include <stddef.h>
#include "tape_wav.h"

#include <stdint.h>

typedef struct tape_src tape_src_t;

/* Open a tape image: a UEF (plain or gzip), a CSW, a WAV recording or a
 * capture text file. The data
 * is copied. Returns NULL and writes a reason to err when the data is not a
 * usable tape. */
tape_src_t *tape_src_open(const uint8_t *data, size_t size, char *err,
                          size_t errcap);

/* Open a WAV recording that stays on its medium: read(ctx, offset, buf, len)
 * is called for each piece as the tape plays, and ctx must stay valid until
 * the source is closed. */
tape_src_t *tape_src_open_stream(tape_wav_read_fn read, void *ctx,
                                 uint64_t size, char *err, size_t errcap);
void tape_src_close(tape_src_t *src);

/* Fetch the next edge without consuming it. Returns 0 at the end. */
int tape_src_peek(tape_src_t *src, uint64_t *edge);
void tape_src_advance(tape_src_t *src);
void tape_src_rewind(tape_src_t *src);

/* Ticks up to the edge last consumed, and the time of the final edge when
 * the source knows it (0 otherwise). */
uint64_t tape_src_position(const tape_src_t *src);
uint64_t tape_src_length(const tape_src_t *src);

/* Data blocks started so far (UEF only, else 0), and in the whole tape. */
unsigned tape_src_block(const tape_src_t *src, unsigned *total);

/* UEF chunk ids that were skipped or refused, one entry per id; returns 0
 * past the last. */
int tape_src_note(const tape_src_t *src, unsigned index, unsigned *chunk_id);

#endif
