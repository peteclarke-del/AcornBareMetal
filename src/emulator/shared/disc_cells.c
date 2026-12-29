#include "disc_track.h"

#include <string.h>

static int cell(const uint8_t *bits, uint32_t i)
{
    return (bits[i >> 3] >> (i & 7u)) & 1;
}

/* A 16-cell word is clock then data cell for each bit, earliest highest. */
static uint8_t word_data(uint16_t w)
{
    uint8_t v = 0;

    for (int k = 0; k < 8; k++)
    {
        v = (uint8_t)(v | (((w >> (2 * k)) & 1u) << k));
    }
    return v;
}

static uint8_t word_clock(uint16_t w)
{
    return word_data((uint16_t)(w >> 1));
}

/* The mark a window of FM cells spells, or -1. */
static int fm_mark(uint16_t w)
{
    uint8_t data = word_data(w);
    uint8_t clock = word_clock(w);

    if (clock == 0xC7u && ((data >= 0xF8u && data <= 0xFBu) || data == 0xFEu))
    {
        return data;
    }
    return clock == 0xD7u && data == 0xFCu ? data : -1;
}

#define MFM_A1X3 0x448944894489ull
#define MFM_C2X3 0x522452245224ull

/* Decode the whole bytes of cells [from, to). */
static uint32_t decode_run(disc_track_t *t, uint32_t n, uint32_t cap,
                           const uint8_t *bits, uint32_t from, uint32_t to)
{
    for (uint32_t x = from; x + 16u <= to && n < cap; x += 16u, n++)
    {
        uint16_t w = 0;

        for (uint32_t j = 0; j < 16u; j++)
        {
            w = (uint16_t)((w << 1) | (unsigned)cell(bits, x + j));
        }
        t->bytes[n] = word_data(w);
        t->flags[n] = 0;
    }
    return n;
}

int disc_track_from_cells(disc_track_t *t, const uint8_t *bits, uint32_t nbits,
                          int enc)
{
    uint32_t cap = nbits / 16u;
    uint32_t n = 0;
    uint32_t from = 0;
    uint64_t sh = 0;

    if (cap == 0u || cap > DISC_TRACK_MAX)
    {
        return -1;
    }
    disc_track_clear(t, enc);
    t->len = cap;
    /* Marks are found by their missing clocks where a run of sync cells
     * leads to them: three A1 (or C2) in MFM, a zero byte in FM. Whole bytes
     * before each are taken from the start of the stretch, so the byte
     * boundary follows the mark. */
    for (uint32_t i = 0; i < nbits; i++)
    {
        int mark = -1;
        unsigned span = enc == DISC_MFM ? 48u : 16u;
        uint32_t p;

        sh = (sh << 1) | (uint64_t)cell(bits, i);
        if (i + 1u < span + (enc == DISC_MFM ? 0u : 16u))
        {
            continue;
        }
        p = i + 1u - span;
        if (enc == DISC_MFM)
        {
            uint64_t w = sh & 0xFFFFFFFFFFFFull;

            mark = w == MFM_A1X3 ? 0xA1 : w == MFM_C2X3 ? 0xC2 : -1;
        }
        else if (((sh >> 16) & 0xFFFFu) == 0xAAAAu)
        {
            mark = fm_mark((uint16_t)sh);
        }
        if (mark < 0 || p < from)
        {
            continue;
        }
        n = decode_run(t, n, cap, bits, from, p);
        for (unsigned k = 0; k < (enc == DISC_MFM ? 3u : 1u) && n < cap; k++)
        {
            t->bytes[n] = (uint8_t)mark;
            t->flags[n] = DT_MARK;
            n++;
        }
        from = i + 1u;
    }
    n = decode_run(t, n, cap, bits, from, nbits);
    if (n < cap)
    {
        memset(t->bytes + n, enc == DISC_MFM ? 0x4E : 0xFF, cap - n);
        memset(t->flags + n, 0, cap - n);
    }
    disc_track_scan(t);
    return 0;
}

/* The cells of one byte after a data bit 'prev'. */
static uint16_t encode_byte(int enc, uint8_t value, unsigned flags, int prev)
{
    uint16_t w = 0;

    if (enc == DISC_FM)
    {
        uint8_t clock = 0xFFu;

        if ((flags & DT_MARK) != 0u)
        {
            clock = value == 0xFCu ? 0xD7u : 0xC7u;
        }
        for (int k = 7; k >= 0; k--)
        {
            w = (uint16_t)((w << 2) | (((clock >> k) & 1u) << 1) |
                           ((value >> k) & 1u));
        }
        return w;
    }
    for (int k = 7; k >= 0; k--)
    {
        int d = (value >> k) & 1;
        int c = prev == 0 && d == 0;

        w = (uint16_t)((w << 2) | ((unsigned)c << 1) | (unsigned)d);
        prev = d;
    }
    if ((flags & DT_MARK) != 0u)
    {
        /* A1 and C2 each omit one clock, in different cells. */
        w = (uint16_t)(w & (value == 0xA1u   ? ~0x0020u
                            : value == 0xC2u ? ~0x0080u
                                             : ~0x0100u));
    }
    return w;
}

uint32_t disc_track_to_cells(const disc_track_t *t, uint8_t *bits,
                             uint32_t cap_bits)
{
    uint32_t cells = 0;
    int prev = t->len > 0u ? t->bytes[t->len - 1u] & 1 : 0;
    uint8_t gap = t->enc == DISC_MFM ? 0x4Eu : 0xFFu;

    for (uint32_t i = 0; cells + 16u <= cap_bits; i++)
    {
        uint8_t value = i < t->len ? t->bytes[i] : gap;
        uint16_t w = encode_byte(t->enc, value, i < t->len ? t->flags[i] : 0u,
                                 prev);

        prev = value & 1;
        for (int k = 15; k >= 0; k--, cells++)
        {
            uint8_t m = (uint8_t)(1u << (cells & 7u));

            bits[cells >> 3] = (uint8_t)(((w >> k) & 1u) != 0u
                                             ? bits[cells >> 3] | m
                                             : bits[cells >> 3] & ~m);
        }
    }
    return cells;
}
