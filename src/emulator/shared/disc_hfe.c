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

/* Version 3 files carry opcodes in the cell stream. */
#define OP_NOP 0xF0u
#define OP_INDEX 0xF1u
#define OP_RATE 0xF2u
#define OP_SKIP 0xF3u
#define OP_RANDOM 0xF4u

static const char k_signature[8] = {'H', 'X', 'C', 'P', 'I', 'C', 'F', 'E'};
static const char k_signature3[8] = {'H', 'X', 'C', 'H', 'F', 'E', 'V', '3'};

static int is_v3(const disc_image_t *img)
{
    return memcmp(img->data, k_signature3, 8) == 0;
}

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
    if (half > out_bytes ||
        offset + (size_t)((total + HFE_BLOCK - 1u) / HFE_BLOCK) * HFE_BLOCK >
            img->size)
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

static void put_cells(uint8_t *bits, uint8_t *weak, uint32_t at,
                      unsigned value, unsigned count, int is_weak)
{
    for (unsigned k = 0; k < count; k++, at++)
    {
        uint8_t m = (uint8_t)(1u << (at & 7u));

        if (((value >> k) & 1u) != 0u)
        {
            bits[at >> 3] |= m;
        }
        if (is_weak)
        {
            weak[at >> 3] |= m;
        }
    }
}

/* Version 3 stream to cells: opcodes are dropped, a skip removes the low
 * cells of the next byte, a random opcode makes the next byte weak. The
 * result starts at the index opcode when there is one. Returns the cells. */
static uint32_t expand_v3(const uint8_t *in, uint32_t n, uint8_t *bits,
                          uint8_t *weak, uint32_t cap_bytes)
{
    uint32_t cells = 0;
    uint32_t index = 0;
    int have_index = 0;
    unsigned skip = 0;
    int rnd = 0;

    memset(bits, 0, cap_bytes);
    memset(weak, 0, cap_bytes);
    for (uint32_t i = 0; i < n; i++)
    {
        unsigned b = in[i];

        if (b >= OP_NOP && b <= OP_RANDOM)
        {
            if (b == OP_INDEX && !have_index)
            {
                index = cells;
                have_index = 1;
            }
            else if (b == OP_RATE)
            {
                i++;
            }
            else if (b == OP_SKIP)
            {
                skip = i + 1u < n ? (unsigned)in[++i] & 7u : 0u;
            }
            else if (b == OP_RANDOM)
            {
                rnd = 1;
            }
            continue;
        }
        if (cells + 8u > cap_bytes * 8u)
        {
            break;
        }
        put_cells(bits, weak, cells, b >> skip, 8u - skip, rnd);
        cells += 8u - skip;
        skip = 0;
        rnd = 0;
    }
    if (have_index && index != 0u && cells != 0u)
    {
        static uint8_t tmp[2u * DISC_TRACK_MAX];
        static uint8_t tmpw[2u * DISC_TRACK_MAX];

        memcpy(tmp, bits, cap_bytes);
        memcpy(tmpw, weak, cap_bytes);
        memset(bits, 0, cap_bytes);
        memset(weak, 0, cap_bytes);
        for (uint32_t i = 0; i < cells; i++)
        {
            uint32_t from = (i + index) % cells;
            uint8_t m = (uint8_t)(1u << (i & 7u));

            if ((tmp[from >> 3] >> (from & 7u) & 1u) != 0u)
            {
                bits[i >> 3] |= m;
            }
            if ((tmpw[from >> 3] >> (from & 7u) & 1u) != 0u)
            {
                weak[i >> 3] |= m;
            }
        }
    }
    return cells;
}

static int hfe_load(const disc_image_t *img, int cyl, int side,
                    disc_track_t *t)
{
    static uint8_t bits[2u * DISC_TRACK_MAX];
    static uint8_t weak[2u * DISC_TRACK_MAX];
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
    if (!is_v3(img))
    {
        return disc_track_from_cells(t, bits, cells, img->enc);
    }
    {
        static uint8_t raw[2u * DISC_TRACK_MAX];

        memcpy(raw, bits, cells / 8u);
        cells = expand_v3(raw, cells / 8u, bits, weak, sizeof bits);
    }
    if (cells == 0u || disc_track_from_cells(t, bits, cells, img->enc) != 0)
    {
        return -1;
    }
    for (uint32_t i = 0; i < t->len; i++)
    {
        if ((weak[2u * i] | weak[2u * i + 1u]) != 0u &&
            (t->flags[i] & DT_MARK) == 0u)
        {
            t->flags[i] |= DT_WEAK;
        }
    }
    return 0;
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
    if ((uint64_t)t->len * 16u > fit)
    {
        return -1;
    }
    /* A version 3 track keeps its length and is padded with nops. */
    cells = disc_track_to_cells(t, bits, is_v3(img) ? t->len * 16u : fit);
    if (cells < fit)
    {
        memset(bits + cells / 8u, OP_NOP, (fit - cells) / 8u);
    }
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

    if (size < HFE_HEADER + HFE_BLOCK ||
        (memcmp(data, k_signature, 8) != 0 &&
         memcmp(data, k_signature3, 8) != 0) ||
        data[8] > 1u)
    {
        return -1;
    }
    enc = data[H_ENCODING] == HFE_FM ? DISC_FM
          : data[H_ENCODING] == HFE_MFM ? DISC_MFM : -1;
    tracks = data[H_TRACKS];
    sides = data[H_SIDES];
    list = (size_t)le16(data + H_LIST) * HFE_BLOCK;
    /* Only double density cells (250 kbit/s) are decoded; a high density
     * file is refused rather than read as garbage. */
    if (enc < 0 || tracks < 1 || sides < 1 || sides > 2 ||
        le16(data + H_RATE) > 300u || list + 4u * (size_t)tracks > size)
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

int disc_hfe_convert(disc_image_t *img)
{
    static disc_track_t t;
    disc_image_t sector = *img;
    disc_image_t hfe;
    size_t size = disc_hfe_size(img->tracks, img->sides, img->enc);

    if (img->format != DISC_SECTOR || size == 0u || img->spare == NULL ||
        img->spare_cap < size ||
        disc_hfe_create(img->spare, img->spare_cap, img->tracks, img->sides,
                        img->enc) == 0u ||
        disc_hfe_open(&hfe, img->spare, size) != 0)
    {
        return -1;
    }
    for (int c = 0; c < img->tracks; c++)
    {
        for (int s = 0; s < img->sides; s++)
        {
            if (disc_image_load(&sector, c, s, &t) == 0 &&
                disc_image_store(&hfe, c, s, &t) != 0)
            {
                return -1;
            }
        }
    }
    hfe.spare = img->spare;
    hfe.spare_cap = img->spare_cap;
    hfe.dirty = 1;
    *img = hfe;
    return 0;
}
