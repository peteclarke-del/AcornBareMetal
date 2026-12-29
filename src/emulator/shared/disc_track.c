#include "disc_track.h"

#include <string.h>

/* Bytes after a header within which its data mark must start. */
#define DAM_WINDOW_FM 30u
#define DAM_WINDOW_MFM 43u

uint16_t disc_crc_step(uint16_t crc, uint8_t value)
{
    crc ^= (uint16_t)(value << 8);
    for (int i = 0; i < 8; i++)
    {
        unsigned shifted = (unsigned)crc << 1;

        crc = (uint16_t)((crc & 0x8000u) != 0u ? shifted ^ 0x1021u : shifted);
    }
    return crc;
}

static uint8_t gap_byte(const disc_track_t *t)
{
    return t->enc == DISC_MFM ? 0x4Eu : 0xFFu;
}

void disc_track_clear(disc_track_t *t, int enc)
{
    memset(t, 0, sizeof(*t));
    t->enc = enc == DISC_MFM ? DISC_MFM : DISC_FM;
    t->len = t->enc == DISC_MFM ? DISC_MFM_LEN : DISC_FM_LEN;
    memset(t->bytes, gap_byte(t), t->len);
}

void disc_track_put(disc_track_t *t, uint8_t value, unsigned flags,
                    unsigned count)
{
    while (count-- != 0u && t->cursor < t->len)
    {
        t->bytes[t->cursor] = value;
        t->flags[t->cursor] = (uint8_t)flags;
        t->cursor++;
    }
}

void disc_track_pad_to(disc_track_t *t, uint32_t pos)
{
    if (pos > t->len)
    {
        pos = t->len;
    }
    if (pos > t->cursor)
    {
        disc_track_put(t, gap_byte(t), 0u, pos - t->cursor);
    }
}

/* Sync and mark: in MFM three A1 with a missing clock and the mark byte, in
 * FM the mark byte alone with its own clock pattern. Returns the CRC after
 * them. */
static uint16_t put_mark(disc_track_t *t, uint8_t mark)
{
    uint16_t crc = 0xFFFFu;

    if (t->enc == DISC_MFM)
    {
        disc_track_put(t, 0x00u, 0u, 12u);
        for (int i = 0; i < 3; i++)
        {
            disc_track_put(t, 0xA1u, DT_MARK, 1u);
            crc = disc_crc_step(crc, 0xA1u);
        }
        disc_track_put(t, mark, 0u, 1u);
    }
    else
    {
        disc_track_put(t, 0x00u, 0u, 6u);
        disc_track_put(t, mark, DT_MARK, 1u);
    }
    return disc_crc_step(crc, mark);
}

static void put_crc(disc_track_t *t, uint16_t crc, int bad)
{
    if (bad)
    {
        crc ^= 0x0001u;
    }
    disc_track_put(t, (uint8_t)(crc >> 8), 0u, 1u);
    disc_track_put(t, (uint8_t)crc, 0u, 1u);
}

int disc_track_add_sector(disc_track_t *t, uint8_t c, uint8_t h, uint8_t r,
                          uint8_t n, uint8_t dam, const uint8_t *data,
                          size_t datalen, unsigned options)
{
    unsigned gap2 = t->enc == DISC_MFM ? 22u : 11u;
    unsigned gap3 = t->enc == DISC_MFM ? 24u : 10u;
    uint32_t size = 128u << (n & 7u);
    unsigned lead = t->enc == DISC_MFM ? 16u : 7u;
    uint32_t need = lead + 6u;
    uint16_t crc;
    uint8_t id[4];

    if ((options & DS_NO_DATA) == 0u)
    {
        need += gap2 + lead + size + 2u;
    }
    if (t->nsec >= DISC_MAX_SECTORS || t->cursor + need > t->len)
    {
        return -1;
    }
    id[0] = c;
    id[1] = h;
    id[2] = r;
    id[3] = n;
    crc = put_mark(t, DISC_IDAM);
    t->sec[t->nsec].id_pos = t->cursor - 1u;
    for (int i = 0; i < 4; i++)
    {
        crc = disc_crc_step(crc, id[i]);
        disc_track_put(t, id[i], 0u, 1u);
    }
    put_crc(t, crc, (options & DS_BAD_ID_CRC) != 0u);
    if ((options & DS_NO_DATA) == 0u)
    {
        disc_track_put(t, gap_byte(t), 0u, gap2);
        crc = put_mark(t, dam);
        for (uint32_t i = 0; i < size; i++)
        {
            uint8_t v = i < datalen && data != NULL ? data[i] : 0u;

            crc = disc_crc_step(crc, v);
            disc_track_put(t, v, 0u, 1u);
        }
        put_crc(t, crc, (options & DS_BAD_DATA_CRC) != 0u);
    }
    disc_track_put(t, gap_byte(t), 0u, gap3);
    t->nsec++;
    return 0;
}

/* A mark at pos: for MFM the byte after three flagged A1, for FM a flagged
 * byte. Returns the mark byte's position, or 0 if pos starts no mark. */
static int mark_at(const disc_track_t *t, uint32_t pos, uint32_t *mark_pos)
{
    if (t->enc == DISC_MFM)
    {
        if (pos + 3u >= t->len || t->flags[pos] != DT_MARK ||
            t->flags[pos + 1u] != DT_MARK || t->flags[pos + 2u] != DT_MARK ||
            t->bytes[pos] != 0xA1u || t->bytes[pos + 1u] != 0xA1u ||
            t->bytes[pos + 2u] != 0xA1u)
        {
            return 0;
        }
        *mark_pos = pos + 3u;
        return 1;
    }
    if ((t->flags[pos] & DT_MARK) == 0u)
    {
        return 0;
    }
    *mark_pos = pos;
    return 1;
}

static uint16_t crc_over(const disc_track_t *t, uint32_t from, uint32_t to,
                         uint16_t crc)
{
    for (uint32_t i = from; i < to; i++)
    {
        crc = disc_crc_step(crc, t->bytes[i]);
    }
    return crc;
}

void disc_track_scan(disc_track_t *t)
{
    uint32_t pos = 0;
    int cur = -1;
    unsigned window = t->enc == DISC_MFM ? DAM_WINDOW_MFM : DAM_WINDOW_FM;
    uint32_t id_end = 0;

    t->nsec = 0;
    while (pos < t->len)
    {
        uint32_t m;
        uint8_t mark;
        unsigned lead = t->enc == DISC_MFM ? 3u : 0u;

        if (!mark_at(t, pos, &m))
        {
            pos++;
            continue;
        }
        mark = t->bytes[m];
        if (mark == DISC_IDAM && m + 6u < t->len && t->nsec < DISC_MAX_SECTORS)
        {
            disc_idam_t *s = &t->sec[t->nsec];
            uint16_t crc = crc_over(t, pos, m + 5u, 0xFFFFu);

            memset(s, 0, sizeof(*s));
            s->id_pos = m;
            s->c = t->bytes[m + 1u];
            s->h = t->bytes[m + 2u];
            s->r = t->bytes[m + 3u];
            s->n = t->bytes[m + 4u];
            s->id_crc_ok = crc == (uint16_t)((t->bytes[m + 5u] << 8) |
                                             t->bytes[m + 6u]);
            cur = t->nsec++;
            id_end = m + 7u;
            pos = m + 7u;
            continue;
        }
        if ((mark == DISC_DAM || mark == DISC_DDAM || mark == 0xF9u ||
             mark == 0xFAu) &&
            cur >= 0 && t->sec[cur].dam_pos == 0u &&
            m - lead <= id_end + window)
        {
            disc_idam_t *s = &t->sec[cur];
            uint32_t size = 128u << (s->n & 7u);
            uint32_t avail = t->len - m - 1u;
            uint16_t crc = crc_over(t, pos, m + 1u, 0xFFFFu);

            s->dam_pos = m;
            s->deleted = mark != DISC_DAM;
            s->data_len = avail < size ? avail : size;
            if (avail >= size + 2u)
            {
                crc = crc_over(t, m + 1u, m + 1u + size, crc);
                s->data_crc_ok =
                    crc == (uint16_t)((t->bytes[m + 1u + size] << 8) |
                                      t->bytes[m + 2u + size]);
                pos = m + 3u + size;
                continue;
            }
        }
        pos = m + 1u;
    }
}

void disc_track_seal_data(disc_track_t *t, int i)
{
    disc_idam_t *s;
    uint32_t size;
    uint32_t from;
    uint16_t crc;

    if (i < 0 || i >= t->nsec || t->sec[i].dam_pos == 0u)
    {
        return;
    }
    s = &t->sec[i];
    size = 128u << (s->n & 7u);
    if (s->dam_pos + 3u + size > t->len)
    {
        return;
    }
    from = t->enc == DISC_MFM ? s->dam_pos - 3u : s->dam_pos;
    crc = crc_over(t, from, s->dam_pos + 1u + size, 0xFFFFu);
    t->bytes[s->dam_pos + 1u + size] = (uint8_t)(crc >> 8);
    t->bytes[s->dam_pos + 2u + size] = (uint8_t)crc;
    s->data_crc_ok = 1u;
}

int disc_track_next_idam(const disc_track_t *t, uint32_t pos)
{
    int first = -1;

    for (int i = 0; i < t->nsec; i++)
    {
        if (t->sec[i].id_pos >= pos)
        {
            return i;
        }
        if (first < 0)
        {
            first = i;
        }
    }
    return first;
}

int disc_flux_decode(disc_track_t *t, int enc, const uint8_t *flux,
                     size_t size)
{
    (void)t;
    (void)enc;
    (void)flux;
    (void)size;
    return -1;
}

uint8_t disc_track_byte(const disc_track_t *t, uint32_t pos, unsigned pass)
{
    uint8_t v = t->bytes[pos];

    if ((t->flags[pos] & DT_WEAK) != 0u)
    {
        v ^= (uint8_t)((pos * 37u + pass * 113u) | 1u);
    }
    return v;
}
