#include "tape_wav.h"

#include <string.h>

#define MAX_CHUNKS 64u

static uint32_t le16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
    return le16(p) | (le16(p + 2) << 16);
}

static void set_err(char *err, size_t errcap, const char *text)
{
    size_t i = 0;

    if (err != NULL && errcap != 0)
    {
        for (; text[i] != '\0' && i + 1u < errcap; i++)
        {
            err[i] = text[i];
        }
        err[i] = '\0';
    }
}

int tape_wav_check(const uint8_t *data, size_t size)
{
    return size >= 12u && memcmp(data, "RIFF", 4) == 0 &&
           memcmp(data + 8, "WAVE", 4) == 0;
}

int tape_wav_open(tape_wav_t *w, tape_wav_read_fn read, void *ctx,
                  uint64_t size, char *err, size_t errcap)
{
    uint8_t h[40];
    uint64_t off = 12;
    int have_fmt = 0;

    memset(w, 0, sizeof(*w));
    w->read = read;
    w->ctx = ctx;
    if (size < 12u || read(ctx, 0, h, 12) != 0 || !tape_wav_check(h, 12))
    {
        set_err(err, errcap, "Not a WAV file");
        return -1;
    }
    for (unsigned n = 0; n < MAX_CHUNKS && off + 8u <= size; n++)
    {
        uint64_t len;

        if (read(ctx, off, h, 8) != 0)
        {
            break;
        }
        len = le32(h + 4);
        if (memcmp(h, "fmt ", 4) == 0 && len >= 16u)
        {
            unsigned tag, align;

            if (off + 8u + 16u > size ||
                read(ctx, off + 8u, h, len >= 40u ? 40u : 16u) != 0)
            {
                break;
            }
            tag = le16(h);
            if (tag == 0xFFFEu && len >= 40u)
            {
                tag = le16(h + 24);
            }
            w->channels = le16(h + 2);
            w->rate = le32(h + 4);
            align = le16(h + 12);
            w->bits = le16(h + 14);
            if (tag != 1u)
            {
                set_err(err, errcap, "WAV is not PCM");
                return -1;
            }
            if ((w->channels != 1u && w->channels != 2u) ||
                (w->bits != 8u && w->bits != 16u) ||
                align != w->channels * (w->bits / 8u))
            {
                set_err(err, errcap, "WAV format not supported");
                return -1;
            }
            if (tape_pcm_init(&w->pcm, w->rate) != 0)
            {
                set_err(err, errcap, "WAV rate not supported");
                return -1;
            }
            have_fmt = 1;
        }
        else if (memcmp(h, "data", 4) == 0)
        {
            if (!have_fmt)
            {
                break;
            }
            w->data_off = off + 8u;
            /* A streamed file may leave the length at 0 or all ones. */
            if (len == 0 || len == 0xFFFFFFFFu || w->data_off + len > size)
            {
                len = size - w->data_off;
            }
            w->data_len = len - len % (w->channels * (w->bits / 8u));
            return 0;
        }
        off += 8u + len + (len & 1u);
    }
    set_err(err, errcap, have_fmt ? "WAV has no data" : "WAV has no format");
    return -1;
}

void tape_wav_rewind(tape_wav_t *w)
{
    tape_pcm_reset(&w->pcm);
    w->pos = 0;
    w->pending_pos = w->pending_len = 0;
}

/* Read the next piece of the recording as mono samples. Returns 0 at the end
 * or on a read failure. */
static int refill(tape_wav_t *w)
{
    uint8_t raw[TAPE_WAV_STEP];
    unsigned frame = w->channels * (w->bits / 8u);
    uint64_t left = w->data_len - w->pos;
    size_t take = left < TAPE_WAV_STEP ? (size_t)left : TAPE_WAV_STEP;

    take -= take % frame;
    if (take == 0 || w->read(w->ctx, w->data_off + w->pos, raw, take) != 0)
    {
        w->pos = w->data_len;
        return 0;
    }
    w->pos += take;
    w->pending_pos = 0;
    w->pending_len = 0;
    for (size_t i = 0; i < take; i += frame)
    {
        int32_t sum = 0;

        for (unsigned c = 0; c < w->channels; c++)
        {
            const uint8_t *s = raw + i + c * (w->bits / 8u);

            sum += w->bits == 8u ? ((int32_t)s[0] - 128) * 256
                                 : (int16_t)le16(s);
        }
        w->pending[w->pending_len++] = (int16_t)(sum / (int32_t)w->channels);
    }
    return 1;
}

int tape_wav_next(tape_wav_t *w, uint64_t *edge)
{
    for (;;)
    {
        if (tape_pcm_pop(&w->pcm, edge))
        {
            return 1;
        }
        if (w->pending_pos >= w->pending_len && !refill(w))
        {
            return 0;
        }
        w->pending_pos += (unsigned)tape_pcm_push(
            &w->pcm, w->pending + w->pending_pos,
            w->pending_len - w->pending_pos);
    }
}

uint64_t tape_wav_duration(const tape_wav_t *w)
{
    uint64_t frames = w->data_len / (w->channels * (w->bits / 8u));

    return (frames / w->rate) * 16000000u +
           ((frames % w->rate) * 16000000u) / w->rate;
}
