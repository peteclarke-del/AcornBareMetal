#include "tape_csw.h"

#include "inflate.h"

#include <stdlib.h>
#include <string.h>

#define MAX_BODY (64u * 1024u * 1024u)
#define MAX_SAMPLES ((uint64_t)1 << 38)
#define TICKS_PER_SECOND 16000000u

static const char csw_magic[23] = "Compressed Square Wave";

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int fail(char *err, size_t errcap, const char *text)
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
    return -1;
}

int tape_csw_check(const uint8_t *data, size_t size)
{
    return size >= 0x20u && memcmp(data, csw_magic, 22) == 0 &&
           data[22] == 0x1Au;
}

void tape_csw_rewind(tape_csw_t *c)
{
    c->pos = 0;
    c->samples = 0;
}

void tape_csw_free(tape_csw_t *c)
{
    free(c->owned);
    c->owned = NULL;
}

int tape_csw_init(tape_csw_t *c, const uint8_t *data, size_t size, char *err,
                  size_t errcap)
{
    size_t start;
    unsigned compression;

    memset(c, 0, sizeof(*c));
    if (!tape_csw_check(data, size))
    {
        return fail(err, errcap, "Not a tape");
    }
    if (data[23] == 1u)
    {
        c->rate = (uint32_t)data[25] | ((uint32_t)data[26] << 8);
        compression = data[27];
        start = 0x20u;
    }
    else if (data[23] == 2u && size >= 0x34u)
    {
        c->rate = rd32(data + 25);
        compression = data[33];
        start = 0x34u + data[35];
    }
    else
    {
        return fail(err, errcap, "Unsupported CSW version");
    }
    if (c->rate == 0u)
    {
        return fail(err, errcap, "CSW sample rate is zero");
    }
    if (start > size)
    {
        return fail(err, errcap, "CSW header is truncated");
    }
    if (compression == 1u)
    {
        c->body = data + start;
        c->len = size - start;
    }
    else if (compression == 2u)
    {
        /* A zlib stream: two header bytes, deflate data, a checksum. */
        const uint8_t *z = data + start;
        size_t zlen = size - start;
        int rc;

        if (zlen < 2u || (z[0] & 0x0Fu) != 8u || (z[1] & 0x20u) != 0u ||
            ((unsigned)z[0] * 256u + z[1]) % 31u != 0u)
        {
            return fail(err, errcap, "Damaged CSW data");
        }
        rc = inflate_raw(z + 2, zlen - 2u, &c->owned, &c->len, MAX_BODY);
        if (rc != INFLATE_OK)
        {
            c->owned = NULL;
            return fail(err, errcap, rc == INFLATE_TOO_BIG
                                         ? "Tape too large"
                                         : "Damaged CSW data");
        }
        c->body = c->owned;
    }
    else
    {
        return fail(err, errcap, "Unsupported CSW compression");
    }
    return 0;
}

int tape_csw_next(tape_csw_t *c, uint64_t *edge)
{
    uint64_t pulse = 0;

    while (pulse == 0u)
    {
        if (c->pos >= c->len)
        {
            return 0;
        }
        pulse = c->body[c->pos++];
        if (pulse == 0u)
        {
            if (c->len - c->pos < 4u)
            {
                c->pos = c->len;
                return 0;
            }
            pulse = rd32(c->body + c->pos);
            c->pos += 4u;
        }
    }
    c->samples += pulse;
    if (c->samples > MAX_SAMPLES)
    {
        c->pos = c->len;
        return 0;
    }
    *edge = c->samples * TICKS_PER_SECOND / c->rate;
    return 1;
}
