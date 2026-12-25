#include "tape_write.h"

#include <stdlib.h>
#include <string.h>

void tape_writer_init(tape_writer_t *w)
{
    memset(w, 0, sizeof(*w));
    w->baud = 1200;
}

void tape_writer_free(tape_writer_t *w)
{
    free(w->buf);
    tape_writer_init(w);
}

void tape_writer_clear(tape_writer_t *w)
{
    w->len = 0;
    w->run = 0;
    w->body_len = 0;
    w->tone_cycles = 0;
    w->emitted_baud = 0;
    w->has_frames = 0;
    w->failed = 0;
}

static void put(tape_writer_t *w, const void *data, size_t n)
{
    if (w->failed != 0)
    {
        return;
    }
    if (w->len + n > w->cap)
    {
        size_t cap = w->cap != 0 ? w->cap : 4096u;
        uint8_t *grown;

        while (cap < w->len + n)
        {
            cap *= 2u;
        }
        grown = (uint8_t *)realloc(w->buf, cap);
        if (grown == NULL)
        {
            w->failed = 1;
            return;
        }
        w->buf = grown;
        w->cap = cap;
    }
    memcpy(w->buf + w->len, data, n);
    w->len += n;
}

static void put_chunk(tape_writer_t *w, unsigned id, const uint8_t *body,
                      size_t n)
{
    uint8_t head[6] = {(uint8_t)id, (uint8_t)(id >> 8), (uint8_t)n,
                       (uint8_t)(n >> 8), (uint8_t)(n >> 16),
                       (uint8_t)(n >> 24)};

    if (w->emitted_baud != w->baud)
    {
        uint8_t baud[8] = {0x17, 0x01, 2, 0, 0, 0, (uint8_t)w->baud,
                           (uint8_t)(w->baud >> 8)};

        put(w, baud, sizeof(baud));
        w->emitted_baud = w->baud;
    }
    put(w, head, sizeof(head));
    put(w, body, n);
}

static void close_run(tape_writer_t *w)
{
    if (w->run == 1 && w->body_len != 0)
    {
        if (w->data_bits == 8u && w->parity == 0 && w->stop_bits == 1u)
        {
            put_chunk(w, 0x0100, w->body, w->body_len);
        }
        else
        {
            uint8_t head[3 + sizeof(w->body)];

            head[0] = (uint8_t)w->data_bits;
            head[1] = (uint8_t)(w->parity == 0 ? 'N'
                                               : (w->parity == 1 ? 'E' : 'O'));
            head[2] = (uint8_t)w->stop_bits;
            memcpy(head + 3, w->body, w->body_len);
            put_chunk(w, 0x0104, head, 3u + w->body_len);
        }
    }
    else if (w->run == 2)
    {
        while (w->tone_cycles != 0u)
        {
            uint32_t n = w->tone_cycles > 65535u ? 65535u : w->tone_cycles;
            uint8_t body[2] = {(uint8_t)n, (uint8_t)(n >> 8)};

            put_chunk(w, 0x0110, body, 2);
            w->tone_cycles -= n;
        }
    }
    w->run = 0;
    w->body_len = 0;
}

void tape_writer_baud(tape_writer_t *w, unsigned baud)
{
    if (baud != w->baud && (baud == 300u || baud == 1200u))
    {
        close_run(w);
        w->baud = baud;
    }
}

void tape_writer_frame(tape_writer_t *w, unsigned value, unsigned data_bits,
                       int parity, unsigned stop_bits)
{
    if (w->run == 1 && (w->data_bits != data_bits || w->parity != parity ||
                        w->stop_bits != stop_bits ||
                        w->body_len == sizeof(w->body)))
    {
        close_run(w);
    }
    if (w->run != 1)
    {
        close_run(w);
        w->run = 1;
        w->data_bits = data_bits;
        w->parity = parity;
        w->stop_bits = stop_bits;
    }
    w->body[w->body_len++] = (uint8_t)value;
    w->has_frames = 1;
}

void tape_writer_idle(tape_writer_t *w, unsigned cells)
{
    if (w->run != 2)
    {
        close_run(w);
        w->run = 2;
    }
    /* A cell is two cycles of carrier at 1200 baud and eight at 300. */
    w->tone_cycles += cells * (w->baud == 300u ? 8u : 2u);
}

void tape_writer_stop(tape_writer_t *w)
{
    close_run(w);
    if (w->has_frames == 0)
    {
        w->len = 0;
        w->emitted_baud = 0;
    }
}

const uint8_t *tape_writer_chunks(const tape_writer_t *w, size_t *len)
{
    if (w->failed != 0 || w->run != 0 || w->len == 0)
    {
        *len = 0;
        return NULL;
    }
    *len = w->len;
    return w->buf;
}
