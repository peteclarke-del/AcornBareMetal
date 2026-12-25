#include "inflate.h"

#include <stdlib.h>
#include <string.h>

#define MAX_BITS 15
#define MAX_LIT 288
#define MAX_DIST 30
#define MAX_CODES (MAX_LIT + MAX_DIST)

typedef struct
{
    const uint8_t *in;
    size_t len;
    size_t pos;
    uint32_t bits;
    unsigned nbits;
    uint8_t *out;
    size_t out_len;
    size_t out_cap;
    size_t max_out;
} state_t;

/* A canonical Huffman code: how many codes of each length, and the symbols
 * in code order. */
typedef struct
{
    uint16_t count[MAX_BITS + 1];
    uint16_t symbol[MAX_LIT];
} huffman_t;

static int need_bits(state_t *s, unsigned n, unsigned *value)
{
    while (s->nbits < n)
    {
        if (s->pos >= s->len)
        {
            return INFLATE_TRUNCATED;
        }
        s->bits |= (uint32_t)s->in[s->pos++] << s->nbits;
        s->nbits += 8u;
    }
    *value = (unsigned)(s->bits & ((1u << n) - 1u));
    s->bits >>= n;
    s->nbits -= n;
    return INFLATE_OK;
}

static int put_byte(state_t *s, uint8_t b)
{
    if (s->out_len == s->out_cap)
    {
        size_t cap = s->out_cap != 0 ? s->out_cap * 2u : 65536u;
        uint8_t *grown;

        if (cap > s->max_out)
        {
            cap = s->max_out;
        }
        if (s->out_len == cap)
        {
            return INFLATE_TOO_BIG;
        }
        grown = (uint8_t *)realloc(s->out, cap);
        if (grown == NULL)
        {
            return INFLATE_NOMEM;
        }
        s->out = grown;
        s->out_cap = cap;
    }
    s->out[s->out_len++] = b;
    return INFLATE_OK;
}

/* Build the decoding tables from code lengths. Returns 0 for a complete
 * code, a positive count of unused code space for an incomplete one, and
 * INFLATE_CORRUPT for an over-subscribed set. */
static int build(huffman_t *h, const uint8_t *length, unsigned n)
{
    uint16_t offs[MAX_BITS + 1];
    int left = 1;

    memset(h->count, 0, sizeof(h->count));
    for (unsigned i = 0; i < n; i++)
    {
        h->count[length[i]]++;
    }
    if (h->count[0] == n)
    {
        return 0;
    }
    for (unsigned len = 1; len <= MAX_BITS; len++)
    {
        left <<= 1;
        left -= h->count[len];
        if (left < 0)
        {
            return INFLATE_CORRUPT;
        }
    }
    offs[1] = 0;
    for (unsigned len = 1; len < MAX_BITS; len++)
    {
        offs[len + 1] = (uint16_t)(offs[len] + h->count[len]);
    }
    for (unsigned i = 0; i < n; i++)
    {
        if (length[i] != 0)
        {
            h->symbol[offs[length[i]]++] = (uint16_t)i;
        }
    }
    return left;
}

/* Decode one symbol, a bit at a time (codes are packed MSB first). */
static int decode(state_t *s, const huffman_t *h, int *symbol)
{
    int code = 0;
    int first = 0;
    int index = 0;

    for (unsigned len = 1; len <= MAX_BITS; len++)
    {
        unsigned bit;
        int count;
        int status = need_bits(s, 1, &bit);

        if (status != INFLATE_OK)
        {
            return status;
        }
        code |= (int)bit;
        count = h->count[len];
        if (code - count < first)
        {
            *symbol = h->symbol[index + (code - first)];
            return INFLATE_OK;
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return INFLATE_CORRUPT;
}

static const uint16_t len_base[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11, 13,
                                      15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                      67, 83, 99, 115, 131, 163, 195, 227, 258};
static const uint8_t len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
                                      1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                      4, 4, 4, 4, 5, 5, 5, 5, 0};
static const uint16_t dist_base[30] = {
    1,   2,   3,   4,   5,   7,    9,    13,   17,   25,
    33,  49,  65,  97,  129, 193,  257,  385,  513,  769,
    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const uint8_t dist_extra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,
                                       4, 4, 5, 5, 6, 6, 7, 7,  8,  8,
                                       9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

static int codes(state_t *s, const huffman_t *lit, const huffman_t *dist)
{
    for (;;)
    {
        int sym;
        int status = decode(s, lit, &sym);

        if (status != INFLATE_OK)
        {
            return status;
        }
        if (sym < 256)
        {
            status = put_byte(s, (uint8_t)sym);
            if (status != INFLATE_OK)
            {
                return status;
            }
        }
        else if (sym == 256)
        {
            return INFLATE_OK;
        }
        else
        {
            unsigned extra;
            unsigned length;
            unsigned distance;
            int d;

            sym -= 257;
            if (sym >= 29)
            {
                return INFLATE_CORRUPT;
            }
            status = need_bits(s, len_extra[sym], &extra);
            if (status != INFLATE_OK)
            {
                return status;
            }
            length = len_base[sym] + extra;
            status = decode(s, dist, &d);
            if (status != INFLATE_OK)
            {
                return status;
            }
            if (d >= MAX_DIST)
            {
                return INFLATE_CORRUPT;
            }
            status = need_bits(s, dist_extra[d], &extra);
            if (status != INFLATE_OK)
            {
                return status;
            }
            distance = dist_base[d] + extra;
            if (distance > s->out_len)
            {
                return INFLATE_CORRUPT;
            }
            while (length-- != 0)
            {
                status = put_byte(s, s->out[s->out_len - distance]);
                if (status != INFLATE_OK)
                {
                    return status;
                }
            }
        }
    }
}

static int stored_block(state_t *s)
{
    unsigned len;
    unsigned nlen;

    s->bits = 0;
    s->nbits = 0;
    if (s->len - s->pos < 4u)
    {
        return INFLATE_TRUNCATED;
    }
    len = s->in[s->pos] | ((unsigned)s->in[s->pos + 1] << 8);
    nlen = s->in[s->pos + 2] | ((unsigned)s->in[s->pos + 3] << 8);
    s->pos += 4;
    if (len != (~nlen & 0xFFFFu))
    {
        return INFLATE_CORRUPT;
    }
    if (s->len - s->pos < len)
    {
        return INFLATE_TRUNCATED;
    }
    for (unsigned i = 0; i < len; i++)
    {
        int status = put_byte(s, s->in[s->pos++]);

        if (status != INFLATE_OK)
        {
            return status;
        }
    }
    return INFLATE_OK;
}

static int fixed_block(state_t *s)
{
    uint8_t lengths[MAX_LIT];
    huffman_t lit;
    huffman_t dist;
    unsigned i = 0;

    for (; i < 144; i++)
    {
        lengths[i] = 8;
    }
    for (; i < 256; i++)
    {
        lengths[i] = 9;
    }
    for (; i < 280; i++)
    {
        lengths[i] = 7;
    }
    for (; i < MAX_LIT; i++)
    {
        lengths[i] = 8;
    }
    (void)build(&lit, lengths, MAX_LIT);
    memset(lengths, 5, MAX_DIST);
    (void)build(&dist, lengths, MAX_DIST);
    return codes(s, &lit, &dist);
}

static int dynamic_block(state_t *s)
{
    static const uint8_t order[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                      11, 4,  12, 3, 13, 2, 14, 1, 15};
    uint8_t lengths[MAX_CODES];
    huffman_t lencode;
    huffman_t lit;
    huffman_t dist;
    unsigned nlen;
    unsigned ndist;
    unsigned ncode;
    unsigned index = 0;
    int status;

    if ((status = need_bits(s, 5, &nlen)) != INFLATE_OK ||
        (status = need_bits(s, 5, &ndist)) != INFLATE_OK ||
        (status = need_bits(s, 4, &ncode)) != INFLATE_OK)
    {
        return status;
    }
    nlen += 257u;
    ndist += 1u;
    ncode += 4u;
    if (nlen > 286u || ndist > MAX_DIST)
    {
        return INFLATE_CORRUPT;
    }
    memset(lengths, 0, sizeof(lengths));
    for (unsigned i = 0; i < ncode; i++)
    {
        unsigned v;

        if ((status = need_bits(s, 3, &v)) != INFLATE_OK)
        {
            return status;
        }
        lengths[order[i]] = (uint8_t)v;
    }
    if (build(&lencode, lengths, 19) != 0)
    {
        return INFLATE_CORRUPT;
    }
    memset(lengths, 0, sizeof(lengths));
    while (index < nlen + ndist)
    {
        int sym;
        unsigned rep;
        unsigned value = 0;

        if ((status = decode(s, &lencode, &sym)) != INFLATE_OK)
        {
            return status;
        }
        if (sym < 16)
        {
            lengths[index++] = (uint8_t)sym;
            continue;
        }
        if (sym == 16)
        {
            if (index == 0)
            {
                return INFLATE_CORRUPT;
            }
            value = lengths[index - 1];
            status = need_bits(s, 2, &rep);
            rep += 3u;
        }
        else if (sym == 17)
        {
            status = need_bits(s, 3, &rep);
            rep += 3u;
        }
        else
        {
            status = need_bits(s, 7, &rep);
            rep += 11u;
        }
        if (status != INFLATE_OK)
        {
            return status;
        }
        if (index + rep > nlen + ndist)
        {
            return INFLATE_CORRUPT;
        }
        while (rep-- != 0)
        {
            lengths[index++] = (uint8_t)value;
        }
    }
    if (lengths[256] == 0)
    {
        return INFLATE_CORRUPT;
    }
    status = build(&lit, lengths, nlen);
    if (status < 0 || (status > 0 && nlen - lit.count[0] != 1u))
    {
        return INFLATE_CORRUPT;
    }
    status = build(&dist, lengths + nlen, ndist);
    if (status < 0 || (status > 0 && ndist - dist.count[0] != 1u))
    {
        return INFLATE_CORRUPT;
    }
    return codes(s, &lit, &dist);
}

/* Inflate from s->pos; on return s->pos is just past the last whole byte
 * consumed. */
static int run(state_t *s)
{
    unsigned last;

    do
    {
        unsigned type;
        int status;

        if ((status = need_bits(s, 1, &last)) != INFLATE_OK ||
            (status = need_bits(s, 2, &type)) != INFLATE_OK)
        {
            return status;
        }
        if (type == 0)
        {
            status = stored_block(s);
        }
        else if (type == 1)
        {
            status = fixed_block(s);
        }
        else if (type == 2)
        {
            status = dynamic_block(s);
        }
        else
        {
            status = INFLATE_CORRUPT;
        }
        if (status != INFLATE_OK)
        {
            return status;
        }
    } while (last == 0);
    /* Give back whole bytes the bit buffer read ahead. */
    s->pos -= s->nbits / 8u;
    s->bits = 0;
    s->nbits = 0;
    return INFLATE_OK;
}

static int finish(state_t *s, int status, uint8_t **out, size_t *out_len)
{
    if (status != INFLATE_OK)
    {
        free(s->out);
        return status;
    }
    if (s->out == NULL)
    {
        s->out = (uint8_t *)malloc(1);
        if (s->out == NULL)
        {
            return INFLATE_NOMEM;
        }
    }
    *out = s->out;
    *out_len = s->out_len;
    return INFLATE_OK;
}

int inflate_raw(const uint8_t *in, size_t in_len, uint8_t **out,
                size_t *out_len, size_t max_out)
{
    state_t s;

    memset(&s, 0, sizeof(s));
    s.in = in;
    s.len = in_len;
    s.max_out = max_out;
    return finish(&s, run(&s), out, out_len);
}

int inflate_is_gzip(const uint8_t *data, size_t size)
{
    return size >= 2u && data[0] == 0x1Fu && data[1] == 0x8Bu;
}

uint32_t inflate_crc32(uint32_t crc, const uint8_t *data, size_t len)
{
    crc = ~crc;
    while (len-- != 0)
    {
        crc ^= *data++;
        for (int k = 0; k < 8; k++)
        {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

int inflate_gzip(const uint8_t *in, size_t in_len, uint8_t **out,
                 size_t *out_len, size_t max_out)
{
    state_t s;
    size_t pos = 10;
    unsigned flags;
    int status;

    if (!inflate_is_gzip(in, in_len))
    {
        return INFLATE_CORRUPT;
    }
    if (in_len < 18u)
    {
        return INFLATE_TRUNCATED;
    }
    if (in[2] != 8u || (in[3] & 0xE0u) != 0)
    {
        return INFLATE_CORRUPT;
    }
    flags = in[3];
    if ((flags & 4u) != 0)
    {
        size_t xlen = (size_t)in[pos] | ((size_t)in[pos + 1] << 8);

        pos += 2u + xlen;
    }
    for (unsigned bit = 8; bit <= 16; bit <<= 1)
    {
        if ((flags & bit) != 0)
        {
            while (pos < in_len && in[pos] != 0)
            {
                pos++;
            }
            pos++;
        }
    }
    if ((flags & 2u) != 0)
    {
        pos += 2u;
    }
    if (pos > in_len || in_len - pos < 8u)
    {
        return INFLATE_TRUNCATED;
    }
    memset(&s, 0, sizeof(s));
    s.in = in;
    s.len = in_len - 8u;
    s.pos = pos;
    s.max_out = max_out;
    status = run(&s);
    if (status == INFLATE_OK)
    {
        const uint8_t *t = in + in_len - 8u;
        uint32_t crc = (uint32_t)t[0] | ((uint32_t)t[1] << 8) |
                       ((uint32_t)t[2] << 16) | ((uint32_t)t[3] << 24);
        uint32_t size = (uint32_t)t[4] | ((uint32_t)t[5] << 8) |
                        ((uint32_t)t[6] << 16) | ((uint32_t)t[7] << 24);

        if (s.pos != in_len - 8u)
        {
            status = INFLATE_CORRUPT;
        }
        else if (crc != inflate_crc32(0, s.out, s.out_len) ||
                 size != (uint32_t)s.out_len)
        {
            status = INFLATE_CHECKSUM;
        }
    }
    return finish(&s, status, out, out_len);
}

uint8_t *inflate_gzip_stored(const uint8_t *data, size_t len, size_t *out_len)
{
    size_t blocks = len / 65535u + 1u;
    size_t total = 10u + len + blocks * 5u + 8u;
    uint8_t *buf = (uint8_t *)malloc(total);
    size_t pos = 10;
    uint32_t crc = inflate_crc32(0, data, len);

    if (buf == NULL)
    {
        return NULL;
    }
    memset(buf, 0, 10);
    buf[0] = 0x1F;
    buf[1] = 0x8B;
    buf[2] = 8;
    buf[9] = 0xFF;
    for (size_t off = 0, n; off < len || off == 0; off += n)
    {
        n = len - off > 65535u ? 65535u : len - off;
        buf[pos++] = off + n >= len ? 1u : 0u;
        buf[pos++] = (uint8_t)n;
        buf[pos++] = (uint8_t)(n >> 8);
        buf[pos++] = (uint8_t)~n;
        buf[pos++] = (uint8_t)(~n >> 8);
        if (n != 0)
        {
            memcpy(buf + pos, data + off, n);
        }
        pos += n;
        if (off + n >= len)
        {
            break;
        }
    }
    for (unsigned i = 0; i < 4; i++)
    {
        buf[pos++] = (uint8_t)(crc >> (8u * i));
    }
    for (unsigned i = 0; i < 4; i++)
    {
        buf[pos++] = (uint8_t)((uint32_t)len >> (8u * i));
    }
    *out_len = pos;
    return buf;
}
