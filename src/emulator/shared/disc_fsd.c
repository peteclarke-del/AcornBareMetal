#include "disc_fsd.h"

#include <string.h>

#define FSD_HEADER 8u
#define FSD_MAX_TRACKS 84u
#define FSD_MAX_SECTORS 32u

/* Error byte: bit 5 is a deleted mark; the CRC errors carry 0x0E, and the
 * 0xE0 group also cuts the data to 128, 256 or 512 bytes. */
#define ERR_DELETED 0x20u

typedef struct
{
    const uint8_t *p;
    const uint8_t *end;
} cursor_t;

static int need(const cursor_t *c, size_t n)
{
    return (size_t)(c->end - c->p) >= n;
}

static int error_ok(unsigned e)
{
    return e == 0u || e == ERR_DELETED || e == 0x0Eu || e == 0x2Eu ||
           e == 0x18u || (e >= 0xE0u && e <= 0xE2u);
}

/* Read the track header at c and step over its sectors. Returns the sector
 * count (0 for an unformatted track), or -1 if the data is malformed;
 * the pointer to the first sector is left in *first. */
static int walk_track(cursor_t *c, int number, const uint8_t **first,
                      int *readable)
{
    unsigned count;

    if (!need(c, 2) || c->p[0] != (unsigned)number)
    {
        return -1;
    }
    count = c->p[1];
    c->p += 2;
    *readable = 0;
    if (count == 0u)
    {
        return 0;
    }
    if (count > FSD_MAX_SECTORS || !need(c, 1) ||
        (c->p[0] != 0x00u && c->p[0] != 0xFFu))
    {
        return -1;
    }
    *readable = c->p[0] == 0xFFu;
    c->p++;
    *first = c->p;
    for (unsigned i = 0; i < count; i++)
    {
        if (!need(c, 4))
        {
            return -1;
        }
        if (*readable)
        {
            unsigned actual;

            if (!need(c, 6) || c->p[4] > 4u || !error_ok(c->p[5]))
            {
                return -1;
            }
            actual = 1u << (7u + c->p[4]);
            c->p += 6;
            if (!need(c, actual))
            {
                return -1;
            }
            c->p += actual;
        }
        else
        {
            c->p += 4;
        }
    }
    return (int)count;
}

/* The first track record, after the header, title and last-track byte. */
static int first_track(const uint8_t *data, size_t size, cursor_t *c)
{
    size_t at = FSD_HEADER;

    while (at < size && data[at] != 0u)
    {
        at++;
    }
    if (at + 2u > size)
    {
        return -1;
    }
    c->p = data + at + 2u;
    c->end = data + size;
    return data[at + 1u] + 1;
}

/* The bytes of a sector's data field and its error byte. */
static unsigned sector_data(const uint8_t *s, int readable, int count,
                            uint8_t *data, unsigned *err)
{
    unsigned logical = 128u << (s[3] & 7u);
    unsigned actual = count > 10 ? 128u : 256u;
    unsigned have;

    *err = 0;
    if (readable)
    {
        actual = 1u << (7u + s[4]);
        *err = s[5];
    }
    have = actual < logical ? actual : logical;
    if (*err >= 0xE0u)
    {
        unsigned cut = 128u << (*err - 0xE0u);

        have = have < cut ? have : cut;
    }
    if (have > 2048u)
    {
        return 0;
    }
    if (readable)
    {
        memcpy(data, s + 6, have);
    }
    else
    {
        memset(data, 0xE5, have);
    }
    return have;
}

/* Lay sector i of count on the track: at its slot of the turn when slotted,
 * else straight after the one before. Returns 0, or -1 if it does not fit. */
static int add_sector(disc_track_t *t, int i, int count, const uint8_t *s,
                      int readable, int slotted)
{
    uint8_t data[2048];
    unsigned err;
    unsigned have = sector_data(s, readable, count, data, &err);

    if (have == 0u)
    {
        return 0;
    }
    if (slotted)
    {
        t->cursor = (uint32_t)((uint64_t)i * t->len / (uint64_t)count);
    }
    return disc_track_add_sector(
        t, s[0], s[1], s[2], s[3] & 7u,
        (err & ERR_DELETED) != 0u ? DISC_DDAM : DISC_DAM, data, have,
        ((err & 0x0Eu) == 0x0Eu || err >= 0xE0u) ? DS_BAD_DATA_CRC : 0u);
}

/* The two discs that read a fuzzy field expect it from byte 24 of the
 * sector, or from 128 on the one that carries "Folio". */
static void mark_weak(disc_track_t *t, int i, const uint8_t *s)
{
    uint8_t data[2048];
    unsigned err;
    unsigned have = sector_data(s, 1, 0, data, &err);
    unsigned from = 24u;

    if (err != 0x0Eu || have < 128u || t->sec[i].dam_pos == 0u ||
        !((s[0] == 39u && s[2] == 9u) || (s[0] == 0u && s[2] == 2u)))
    {
        return;
    }
    if (s[0] == 39u && have > 128u && memcmp(data + 0x20, "Folio", 5) == 0)
    {
        from = 128u;
    }
    for (unsigned k = from; k < have; k++)
    {
        t->flags[t->sec[i].dam_pos + 1u + k] |= DT_WEAK;
    }
}

static int fsd_load(const disc_image_t *img, int cyl, int side,
                    disc_track_t *t)
{
    cursor_t c;
    const uint8_t *first = NULL;
    const uint8_t *s;
    int readable = 0;
    int count = 0;

    if (side != 0 || cyl < 0 || cyl >= img->tracks ||
        first_track(img->data, img->size, &c) < 0)
    {
        return -1;
    }
    disc_track_clear(t, DISC_FM);
    for (int n = 0; n <= cyl; n++)
    {
        if (c.p == c.end)
        {
            return 0; /* unformatted */
        }
        count = walk_track(&c, n, &first, &readable);
        if (count < 0)
        {
            return -1;
        }
    }
    /* Sectors keep their slots of the turn unless that leaves one too little
     * room, when they are packed from the index. */
    for (int slotted = 1; slotted >= 0; slotted--)
    {
        int fits = 1;

        disc_track_clear(t, DISC_FM);
        s = first;
        for (int i = 0; i < count; i++)
        {
            fits &= add_sector(t, i, count, s, readable, slotted) == 0;
            if (slotted &&
                t->cursor > (uint64_t)(i + 1) * t->len / (uint64_t)count)
            {
                fits = 0; /* ran into the next slot */
            }
            s += readable ? 6u + (1u << (7u + s[4])) : 4u;
        }
        if (fits)
        {
            break;
        }
    }
    disc_track_scan(t);
    if (readable && t->nsec == count)
    {
        s = first;
        for (int i = 0; i < count; i++)
        {
            mark_weak(t, i, s);
            s += 6u + (1u << (7u + s[4]));
        }
    }
    return 0;
}

int disc_fsd_open(disc_image_t *img, uint8_t *data, size_t size)
{
    cursor_t c;
    int tracks;

    if (size < FSD_HEADER + 2u || memcmp(data, "FSD", 3) != 0)
    {
        return -1;
    }
    tracks = first_track(data, size, &c);
    if (tracks < 1 || tracks > (int)FSD_MAX_TRACKS)
    {
        return -1;
    }
    for (int n = 0; n < tracks; n++)
    {
        const uint8_t *first;
        int readable;

        if (c.p == c.end)
        {
            break; /* the rest are unformatted */
        }
        if (walk_track(&c, n, &first, &readable) < 0)
        {
            return -1;
        }
    }
    if (c.p != c.end)
    {
        return -1; /* the last track ends the file */
    }
    memset(img, 0, sizeof(*img));
    img->format = DISC_FSD;
    img->data = data;
    img->size = size;
    img->enc = DISC_FM;
    img->sides = 1;
    img->tracks = tracks;
    img->writable = 0;
    img->load = fsd_load;
    img->store = NULL;
    return 0;
}
