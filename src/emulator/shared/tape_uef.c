#include "tape_uef.h"
#include "acorn_debug.h"

#include <string.h>

#define UEF_HEADER 12u
#define TICKS_PER_SECOND 16000000.0
#define MAX_GAP_TICKS 57600000000.0 /* one hour */

/* One quarter cycle of the base frequency is the time unit: a fast
 * half cycle lasts 1, a slow one 2. */
enum
{
    M_NONE,
    M_FRAME,
    M_BITS,
    M_DUMMY,
    M_SECURITY
};

static const char uef_magic[10] = {'U', 'E', 'F', ' ', 'F', 'i',
                                   'l', 'e', '!', '\0'};

static unsigned rd16(const uint8_t *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static double rdfloat(const uint8_t *p)
{
    uint32_t bits = rd32(p);
    float f;

    memcpy(&f, &bits, sizeof(f));
    return (double)f;
}

static void set_rate(tape_uef_t *g, double freq)
{
    double per_q = 4000000.0 / freq;
    uint32_t whole = (uint32_t)per_q;

    g->tick_int = whole;
    /* Rounded up so whole multiples of a repeating fraction carry. */
    double frac = (per_q - (double)whole) * 4294967296.0;

    g->tick_frac = (uint32_t)frac;
    if ((double)g->tick_frac < frac)
    {
        g->tick_frac++;
    }
}

static void add_q(tape_uef_t *g, uint32_t n)
{
    uint64_t f = (uint64_t)g->frac + (uint64_t)n * g->tick_frac;

    g->ticks += (uint64_t)n * g->tick_int + (f >> 32);
    g->frac = (uint32_t)f;
}

static void add_ticks(tape_uef_t *g, double ticks)
{
    if (ticks > 0.0)
    {
        g->ticks += (uint64_t)(ticks > MAX_GAP_TICKS ? MAX_GAP_TICKS : ticks);
    }
}

static void note(tape_uef_t *g, uint16_t id)
{
    for (unsigned i = 0; i < g->note_count; i++)
    {
        if (g->notes[i] == id)
        {
            return;
        }
    }
    if (g->note_count < TAPE_UEF_MAX_NOTES)
    {
        g->notes[g->note_count++] = id;
    }
}

int tape_uef_check(const uint8_t *data, size_t size)
{
    return size >= sizeof(uef_magic) &&
           memcmp(data, uef_magic, sizeof(uef_magic)) == 0;
}

void tape_uef_rewind(tape_uef_t *g)
{
    g->pos = UEF_HEADER;
    g->mode = M_NONE;
    g->ticks = 0;
    g->frac = 0;
    g->baud = 1200;
    set_rate(g, 1200.0);
    g->run_left = 0;
    g->frame_n = 0;
    g->frame_i = 0;
    g->tail_tone = 0;
    g->blocks = 0;
}

int tape_uef_init(tape_uef_t *g, const uint8_t *data, size_t size)
{
    size_t pos = UEF_HEADER;

    if (!tape_uef_check(data, size) || size < UEF_HEADER)
    {
        return -1;
    }
    memset(g, 0, sizeof(*g));
    g->data = data;
    while (size - pos >= 6u)
    {
        uint32_t len = rd32(data + pos + 2u);
        unsigned id = rd16(data + pos);

        if (len > size - pos - 6u)
        {
            break;
        }
        if (id == 0x0100u || id == 0x0102u || id == 0x0104u)
        {
            g->blocks_total++;
        }
        pos += 6u + len;
    }
    g->truncated = pos != size;
    g->end = pos;
    tape_uef_rewind(g);
    return 0;
}

static void bit_run(tape_uef_t *g, unsigned bit)
{
    unsigned rep = g->baud == 300u ? 4u : 1u;

    if (bit == 2u)
    {
        g->run_left = 2u;
        g->run_q = 1u;
    }
    else if (bit == 0u)
    {
        g->run_left = 2u * rep;
        g->run_q = 2u;
    }
    else
    {
        g->run_left = 4u * rep;
        g->run_q = 1u;
    }
}

static void carrier(tape_uef_t *g, uint32_t cycles)
{
    g->run_left = cycles * 2u;
    g->run_q = 1u;
}

/* Lay out one packet: start bit, data bits LSB first, parity, stop bits. */
static void build_frame(tape_uef_t *g, unsigned value, unsigned nbits)
{
    unsigned n = 0;
    unsigned ones = 0;

    g->frame[n++] = 0;
    for (unsigned i = 0; i < nbits; i++)
    {
        unsigned b = (value >> i) & 1u;

        ones += b;
        g->frame[n++] = (uint8_t)b;
    }
    if (g->parity != 0)
    {
        g->frame[n++] = (uint8_t)((ones & 1u) ^ (g->parity == 2 ? 1u : 0u));
    }
    for (unsigned i = 0; i < g->stop_bits; i++)
    {
        g->frame[n++] = 1;
    }
    if (g->extra_wave)
    {
        g->frame[n++] = 2;
    }
    g->frame_n = n;
    g->frame_i = 0;
}

static void plain_format(tape_uef_t *g)
{
    g->data_bits = 8;
    g->parity = 0;
    g->stop_bits = 1;
    g->extra_wave = 0;
}

/* Start the chunk at pos. Returns -1 at the end, 1 when a run is ready, 0
 * to carry on. */
static int load_chunk(tape_uef_t *g)
{
    const uint8_t *b;
    unsigned id;
    size_t len;

    if (g->pos >= g->end)
    {
        return -1;
    }
    id = rd16(g->data + g->pos);
    len = rd32(g->data + g->pos + 2u);
    g->body = g->pos + 6u;
    g->clen = len;
    g->cpos = 0;
    g->id = (uint16_t)id;
    g->pos = g->body + len;
    DEVTRACE(DEVTRACE_TAPE, DEVTRACE_BLOCK, id, len);
    b = g->data + g->body;

    switch (id)
    {
    case 0x0100u:
        plain_format(g);
        g->blocks++;
        g->mode = M_FRAME;
        break;
    case 0x0104u:
        g->blocks++;
        if (len < 3u || (b[0] != 7u && b[0] != 8u) ||
            (b[1] != 'N' && b[1] != 'E' && b[1] != 'O'))
        {
            note(g, (uint16_t)id);
            break;
        }
        g->data_bits = b[0];
        g->parity = b[1] == 'N' ? 0 : (b[1] == 'E' ? 1 : 2);
        g->extra_wave = (b[2] & 0x80u) != 0;
        g->stop_bits = g->extra_wave ? 256u - b[2] : b[2];
        if (g->stop_bits > 8u)
        {
            note(g, (uint16_t)id);
            break;
        }
        g->cpos = 3;
        g->mode = M_FRAME;
        break;
    case 0x0102u:
        g->blocks++;
        if (len < 1u || b[0] > len * 8u)
        {
            note(g, (uint16_t)id);
            break;
        }
        g->bit_n = (uint64_t)len * 8u - b[0];
        g->bit_i = 0;
        g->mode = M_BITS;
        break;
    case 0x0110u:
        if (len < 2u)
        {
            break;
        }
        carrier(g, rd16(b));
        return 1;
    case 0x0111u:
        if (len < 4u)
        {
            break;
        }
        g->tail_tone = rd16(b + 2);
        g->mode = M_DUMMY;
        carrier(g, rd16(b));
        return 1;
    case 0x0114u:
    {
        uint32_t n;

        if (len < 5u)
        {
            note(g, (uint16_t)id);
            break;
        }
        n = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16);
        if (n == 0u || len - 5u < ((size_t)n + 7u) / 8u)
        {
            note(g, (uint16_t)id);
            break;
        }
        g->sec_first_pulse = b[3] == 'P';
        g->sec_last_pulse = b[4] == 'P';
        g->bit_n = n;
        g->bit_i = 0;
        g->mode = M_SECURITY;
        break;
    }
    case 0x0112u:
        if (len >= 2u)
        {
            add_q(g, 2u * rd16(b));
        }
        break;
    case 0x0116u:
        if (len >= 4u)
        {
            add_ticks(g, rdfloat(b) * TICKS_PER_SECOND);
        }
        break;
    case 0x0113u:
        if (len >= 4u)
        {
            double f = rdfloat(b);

            if (f >= 600.0 && f <= 2400.0)
            {
                set_rate(g, f);
            }
            else
            {
                note(g, (uint16_t)id);
            }
        }
        break;
    case 0x0117u:
        if (len >= 2u && (rd16(b) == 300u || rd16(b) == 1200u))
        {
            g->baud = rd16(b);
        }
        else
        {
            note(g, (uint16_t)id);
        }
        break;
    case 0x0000u: /* origin */
    case 0x0001u: /* manual */
    case 0x0005u: /* target machine */
    case 0x0120u: /* position marker */
    case 0x0130u: /* tape set */
    case 0x0131u: /* tape side */
        break;
    default:
        note(g, (uint16_t)id);
        break;
    }
    return 0;
}

/* Load the next run of half cycles, moving through chunks as needed. */
static int next_run(tape_uef_t *g)
{
    for (;;)
    {
        int r;

        switch (g->mode)
        {
        case M_FRAME:
            if (g->frame_i < g->frame_n)
            {
                bit_run(g, g->frame[g->frame_i++]);
                return 1;
            }
            if (g->cpos < g->clen)
            {
                build_frame(g, g->data[g->body + g->cpos++],
                            g->data_bits);
                continue;
            }
            g->mode = M_NONE;
            if (g->tail_tone != 0u)
            {
                carrier(g, g->tail_tone);
                g->tail_tone = 0;
                return 1;
            }
            continue;
        case M_BITS:
            if (g->bit_i < g->bit_n)
            {
                unsigned byte = g->data[g->body + (size_t)(g->bit_i >> 3)];

                bit_run(g, (byte >> (g->bit_i & 7u)) & 1u);
                g->bit_i++;
                return 1;
            }
            g->mode = M_NONE;
            continue;
        case M_SECURITY:
            if (g->bit_i < g->bit_n)
            {
                unsigned byte = g->data[g->body + 5u + (size_t)(g->bit_i >> 3)];
                unsigned bit = (byte >> (7u - (g->bit_i & 7u))) & 1u;
                int pulse = (g->bit_i == 0u && g->sec_first_pulse) ||
                            (g->bit_i + 1u == g->bit_n && g->sec_last_pulse);

                g->run_q = bit != 0u ? 1u : 2u;
                g->run_left = pulse ? 1u : 2u;
                g->bit_i++;
                return 1;
            }
            g->mode = M_NONE;
            continue;
        case M_DUMMY:
            /* The dummy byte is &AA in an ordinary 8N1 packet. */
            plain_format(g);
            build_frame(g, 0xAAu, 8u);
            g->cpos = g->clen;
            g->mode = M_FRAME;
            continue;
        default:
            r = load_chunk(g);
            if (r < 0)
            {
                return 0;
            }
            if (r > 0)
            {
                return 1;
            }
            continue;
        }
    }
}

int tape_uef_next(tape_uef_t *g, uint64_t *edge)
{
    while (g->run_left == 0u)
    {
        if (!next_run(g))
        {
            return 0;
        }
    }
    add_q(g, g->run_q);
    g->run_left--;
    *edge = g->ticks;
    return 1;
}
