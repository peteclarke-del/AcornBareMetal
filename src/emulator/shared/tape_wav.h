#ifndef TAPE_WAV_H
#define TAPE_WAV_H

/* WAV cassette recordings as an edge generator. The file is read through a
 * callback in small pieces and decoded as it goes (tape_pcm.h), so it is
 * never held whole. Reads PCM, 8 or 16 bit, mono or stereo (the channels are
 * averaged), 8000 to 48000 Hz, plain or WAVE_FORMAT_EXTENSIBLE. */

#include "tape_pcm.h"

#include <stddef.h>
#include <stdint.h>

/* Read len bytes at offset into buf; 0 on success. */
typedef int (*tape_wav_read_fn)(void *ctx, uint64_t offset, void *buf,
                                size_t len);

#define TAPE_WAV_STEP 1024u

typedef struct
{
    tape_wav_read_fn read;
    void *ctx;
    uint64_t data_off;
    uint64_t data_len;
    uint64_t pos; /* bytes of data consumed */
    unsigned channels;
    unsigned bits;
    uint32_t rate;
    tape_pcm_t pcm;
    int16_t pending[TAPE_WAV_STEP];
    unsigned pending_pos, pending_len;
} tape_wav_t;

/* True when the data begins like a RIFF/WAVE file. */
int tape_wav_check(const uint8_t *data, size_t size);

/* Read the headers of a file of the given size. Returns 0, or -1 with a
 * reason in err. */
int tape_wav_open(tape_wav_t *w, tape_wav_read_fn read, void *ctx,
                  uint64_t size, char *err, size_t errcap);
void tape_wav_rewind(tape_wav_t *w);

/* The next transition in 16 MHz ticks; 0 at the end of the recording. */
int tape_wav_next(tape_wav_t *w, uint64_t *edge);

/* Length of the recording in ticks. */
uint64_t tape_wav_duration(const tape_wav_t *w);

#endif
