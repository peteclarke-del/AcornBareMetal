#include "disc_image.h"

#include <string.h>

void disc_image_sector_init(disc_image_t *img, uint8_t *data, size_t size,
                            int enc, int sides, int tracks, int sectors,
                            int sector_size)
{
    memset(img, 0, sizeof(*img));
    img->format = DISC_SECTOR;
    img->data = data;
    img->size = size;
    img->enc = enc;
    img->sides = sides;
    img->tracks = tracks;
    img->sectors = sectors;
    img->sector_size = sector_size;
    img->writable = 1;
}

static int size_code(int bytes)
{
    int n = 0;

    while ((128 << n) < bytes && n < 7)
    {
        n++;
    }
    return n;
}

static int in_range(const disc_image_t *img, int cyl, int side)
{
    return cyl >= 0 && cyl < img->tracks && side >= 0 && side < img->sides;
}

static size_t track_offset(const disc_image_t *img, int cyl, int side)
{
    return ((size_t)cyl * (size_t)img->sides + (size_t)side) *
           (size_t)img->sectors * (size_t)img->sector_size;
}

/* Headers carry the side in MFM discs; DFS leaves it zero. */
static uint8_t header_side(const disc_image_t *img, int side)
{
    return img->enc == DISC_MFM ? (uint8_t)side : 0u;
}

int disc_image_load(const disc_image_t *img, int cyl, int side,
                    disc_track_t *t)
{
    size_t base = track_offset(img, cyl, side);

    if (img->format != DISC_SECTOR)
    {
        return img->load != NULL ? img->load(img, cyl, side, t) : -1;
    }
    if (!in_range(img, cyl, side) || img->sectors <= 0)
    {
        return -1;
    }
    disc_track_clear(t, img->enc);
    /* Sector n starts n slots of a turn along, so the rotation timing is the
     * same whatever the sector count. */
    for (int i = 0; i < img->sectors; i++)
    {
        size_t at = base + (size_t)i * (size_t)img->sector_size;
        const uint8_t *src = at < img->size ? img->data + at : NULL;
        size_t have = src != NULL && img->size - at < (size_t)img->sector_size
                          ? img->size - at
                          : (size_t)img->sector_size;

        t->cursor =
            (uint32_t)((uint64_t)i * t->len / (uint64_t)img->sectors);
        if (disc_track_add_sector(t, (uint8_t)cyl, header_side(img, side),
                                  (uint8_t)i, (uint8_t)size_code(img->sector_size),
                                  DISC_DAM, src, src != NULL ? have : 0u,
                                  0u) != 0)
        {
            break;
        }
    }
    return 0;
}

/* The track does not fit the sector image: become a track image if there is
 * room to, and keep the track there. */
static int reshape(disc_image_t *img, int cyl, int side, const disc_track_t *t)
{
    if (img->convert == NULL || img->convert(img) != 0)
    {
        return DISC_SHAPE;
    }
    img->converted = 1;
    return disc_image_store(img, cyl, side, t);
}

int disc_image_store(disc_image_t *img, int cyl, int side,
                     const disc_track_t *t)
{
    size_t base = track_offset(img, cyl, side);
    int n = size_code(img->sector_size);
    uint8_t seen[DISC_MAX_SECTORS] = {0};

    if (img->format != DISC_SECTOR)
    {
        return img->store != NULL && img->writable
                   ? img->store(img, cyl, side, t)
                   : -1;
    }
    if (!in_range(img, cyl, side) || !img->writable)
    {
        return -1;
    }
    if (t->enc != img->enc || t->nsec != img->sectors ||
        img->sectors > DISC_MAX_SECTORS)
    {
        return reshape(img, cyl, side, t);
    }
    for (int i = 0; i < t->nsec; i++)
    {
        const disc_idam_t *s = &t->sec[i];

        if (s->c != cyl || s->h != header_side(img, side) || s->n != n ||
            s->r >= img->sectors || seen[s->r] != 0u || !s->id_crc_ok ||
            s->dam_pos == 0u || s->deleted || !s->data_crc_ok ||
            s->data_len != (uint32_t)img->sector_size)
        {
            return reshape(img, cyl, side, t);
        }
        seen[s->r] = 1u;
    }
    for (int i = 0; i < t->nsec; i++)
    {
        const disc_idam_t *s = &t->sec[i];
        size_t at = base + (size_t)s->r * (size_t)img->sector_size;

        if (at + (size_t)img->sector_size <= img->size)
        {
            memcpy(img->data + at, t->bytes + s->dam_pos + 1u,
                   (size_t)img->sector_size);
        }
    }
    img->dirty = 1;
    return 0;
}

int disc_image_head(const disc_image_t *img, uint8_t out[512])
{
    static disc_track_t t;
    int found = 0;

    if (disc_image_load(img, 0, 0, &t) != 0)
    {
        return -1;
    }
    disc_track_scan(&t);
    for (int i = 0; i < t.nsec; i++)
    {
        const disc_idam_t *s = &t.sec[i];

        if (s->r < 2u && s->dam_pos != 0u && s->data_len >= 256u &&
            s->dam_pos + 257u <= t.len && (found & (1 << s->r)) == 0)
        {
            memcpy(out + 256u * s->r, t.bytes + s->dam_pos + 1u, 256u);
            found |= 1 << s->r;
        }
    }
    return found == 3 ? 0 : -1;
}

uint8_t *disc_image_sector_ptr(disc_image_t *img, int cyl, int side, int r)
{
    size_t at;

    if (img->format != DISC_SECTOR || !in_range(img, cyl, side) || r < 0 ||
        r >= img->sectors)
    {
        return NULL;
    }
    at = track_offset(img, cyl, side) +
         (size_t)r * (size_t)img->sector_size;
    return at + (size_t)img->sector_size <= img->size ? img->data + at : NULL;
}
