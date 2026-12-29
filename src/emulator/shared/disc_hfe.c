#include "disc_hfe.h"

#include <string.h>

#define HFE_HEADER 512u
#define HFE_BLOCK 512u
#define HFE_HALF 256u

#define HFE_MFM 0u
#define HFE_FM 2u

/* Header offsets. */
#define H_TRACKS 9u
#define H_SIDES 10u
#define H_ENCODING 11u
#define H_RATE 12u
#define H_RPM 14u
#define H_INTERFACE 16u
#define H_LIST 18u

static const char k_signature[8] = {'H', 'X', 'C', 'P', 'I', 'C', 'F', 'E'};

static unsigned le16(const uint8_t *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8);
}

/* Cells and bytes in a turn of one side. */
static uint32_t side_bytes(int enc)
{
    return (enc == DISC_MFM ? DISC_HFE_MFM_CELLS : DISC_HFE_FM_CELLS) / 8u;
}

static uint32_t track_bytes(int enc)
{
    return 2u * side_bytes(enc);
}

static uint32_t track_blocks(int enc)
{
    return (track_bytes(enc) + HFE_BLOCK - 1u) / HFE_BLOCK;
}

/* Where track cyl starts and the bytes it holds, from the track list. */
static int track_entry(const disc_image_t *img, int cyl, size_t *offset,
                       uint32_t *bytes)
{
    const uint8_t *list;
    const uint8_t *e;

    if (cyl < 0 || cyl >= img->tracks)
    {
        return -1;
    }
    list = img->data + (size_t)le16(img->data + H_LIST) * HFE_BLOCK;
    e = list + 4u * (size_t)cyl;
    *offset = (size_t)le16(e) * HFE_BLOCK;
    *bytes = le16(e + 2);
    return 0;
}

/* The cells of one side of a track, gathered from the interleaved blocks:
 * returns the number of cells, or 0 if the track lies outside the file. */
static uint32_t gather(const disc_image_t *img, int cyl, int side,
                       uint8_t *out, uint32_t out_bytes, int write,
                       const uint8_t *in)
{
    size_t offset;
    uint32_t total;
    uint32_t half;

    if (track_entry(img, cyl, &offset, &total) != 0)
    {
        return 0;
    }
    half = total / 2u;
    if (half > out_bytes || offset + (size_t)track_blocks(img->enc) * HFE_BLOCK > img->size)
    {
        return 0;
    }
    for (uint32_t b = 0; b * HFE_HALF < half; b++)
    {
        uint32_t take = half - b * HFE_HALF < HFE_HALF ? half - b * HFE_HALF
                                                        : HFE_HALF;
        uint8_t *src = img->data + offset + (size_t)b * HFE_BLOCK +
                       (size_t)side * HFE_HALF;

        if (write != 0)
        {
            memcpy(src, in + (size_t)b * HFE_HALF, take);
        }
        else
        {
            memcpy(out + (size_t)b * HFE_HALF, src, take);
        }
    }
    return half * 8u;
}

static int hfe_load(const disc_image_t *img, int cyl, int side,
                    disc_track_t *t)
{
    static uint8_t bits[2u * DISC_TRACK_MAX];
    uint32_t cells;

    if (side < 0 || side >= img->sides)
    {
        return -1;
    }
    cells = gather(img, cyl, side, bits, sizeof bits, 0, NULL);
    if (cells == 0u)
    {
        return -1;
    }
    return disc_track_from_cells(t, bits, cells, img->enc);
}

static int hfe_store(disc_image_t *img, int cyl, int side,
                     const disc_track_t *t)
{
    static uint8_t bits[2u * DISC_TRACK_MAX];
    size_t offset;
    uint32_t total;
    uint32_t cells;
    uint32_t fit;

    if (side < 0 || side >= img->sides || t->enc != img->enc ||
        track_entry(img, cyl, &offset, &total) != 0)
    {
        return -1;
    }
    fit = (total / 2u) * 8u;
    if (fit > sizeof bits * 8u)
    {
        return -1;
    }
    cells = disc_track_to_cells(t, bits, fit);
    if (cells == 0u || gather(img, cyl, side, NULL, sizeof bits, 1, bits) == 0u)
    {
        return -1;
    }
    img->dirty = 1;
    return 0;
}

int disc_hfe_open(disc_image_t *img, uint8_t *data, size_t size)
{
    int enc;
    int tracks;
    int sides;
    size_t list;

    if (size < HFE_HEADER + HFE_BLOCK || memcmp(data, k_signature, 8) != 0 ||
        data[8] > 1u)
    {
        return -1;
    }
    enc = data[H_ENCODING] == HFE_FM ? DISC_FM
          : data[H_ENCODING] == HFE_MFM ? DISC_MFM : -1;
    tracks = data[H_TRACKS];
    sides = data[H_SIDES];
    list = (size_t)le16(data + H_LIST) * HFE_BLOCK;
    if (enc < 0 || tracks < 1 || sides < 1 || sides > 2 ||
        list + 4u * (size_t)tracks > size)
    {
        return -1;
    }
    memset(img, 0, sizeof(*img));
    img->format = DISC_HFE;
    img->data = data;
    img->size = size;
    img->enc = enc;
    img->sides = sides;
    img->tracks = tracks;
    img->writable = data[8] == 0u;
    img->load = hfe_load;
    img->store = hfe_store;
    for (int c = 0; c < tracks; c++)
    {
        size_t off = (size_t)le16(data + list + 4u * (size_t)c) * HFE_BLOCK;
        uint32_t bytes = le16(data + list + 4u * (size_t)c + 2u);

        if (bytes / 2u > DISC_TRACK_MAX * 2u || off + (size_t)((bytes + HFE_BLOCK - 1u) / HFE_BLOCK) * HFE_BLOCK > size)
        {
            return -1;
        }
    }
    return 0;
}

size_t disc_hfe_size(int tracks, int sides, int enc)
{
    if (tracks < 1 || tracks > 84 || sides < 1 || sides > 2)
    {
        return 0;
    }
    return (size_t)HFE_HEADER + (size_t)HFE_BLOCK +
           (size_t)tracks * track_blocks(enc) * HFE_BLOCK;
}

size_t disc_hfe_create(uint8_t *buf, size_t cap, int tracks, int sides,
                       int enc)
{
    size_t size = disc_hfe_size(tracks, sides, enc);
    unsigned blocks = track_blocks(enc);
    disc_image_t img;
    disc_track_t gap;

    if (size == 0u || size > cap)
    {
        return 0;
    }
    memset(buf, 0xFF, size);
    memset(buf, 0, HFE_HEADER);
    memcpy(buf, k_signature, 8);
    buf[H_TRACKS] = (uint8_t)tracks;
    buf[H_SIDES] = (uint8_t)sides;
    buf[H_ENCODING] = enc == DISC_MFM ? HFE_MFM : HFE_FM;
    buf[H_RATE] = 250u & 0xFFu;
    buf[H_RATE + 1] = 0;
    buf[H_RPM] = 300u & 0xFFu;
    buf[H_RPM + 1] = (uint8_t)(300u >> 8);
    buf[H_INTERFACE] = 7;
    buf[17] = 1;
    buf[H_LIST] = 1;
    buf[H_LIST + 1] = 0;
    buf[20] = 0xFF;
    buf[21] = 0xFF;
    buf[22] = 0xFF;
    memset(buf + HFE_HEADER, 0, HFE_BLOCK);
    for (int c = 0; c < tracks; c++)
    {
        unsigned at = 2u + (unsigned)c * blocks;
        uint8_t *e = buf + HFE_HEADER + 4u * (size_t)c;

        e[0] = (uint8_t)at;
        e[1] = (uint8_t)(at >> 8);
        e[2] = (uint8_t)track_bytes(enc);
        e[3] = (uint8_t)(track_bytes(enc) >> 8);
    }
    if (disc_hfe_open(&img, buf, size) != 0)
    {
        return 0;
    }
    disc_track_clear(&gap, enc);
    for (int c = 0; c < tracks; c++)
    {
        for (int s = 0; s < sides; s++)
        {
            (void)hfe_store(&img, c, s, &gap);
        }
    }
    return size;
}
