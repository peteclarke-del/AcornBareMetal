#include "disc_hfe.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static disc_track_t track;
static disc_track_t back;
static uint8_t bits[2u * DISC_TRACK_MAX];

static void build(int enc)
{
    static uint8_t data[512];

    for (int i = 0; i < 512; i++)
    {
        data[i] = (uint8_t)(i * 7 + 1);
    }
    disc_track_clear(&track, enc);
    track.cursor = 40;
    disc_track_add_sector(&track, 3, 0, 1, 2, DISC_DAM, data, 512, 0);
    disc_track_add_sector(&track, 3, 0, 2, 2, DISC_DDAM, data, 512,
                          DS_BAD_DATA_CRC);
    disc_track_add_sector(&track, 3, 0, 3, 1, DISC_DAM, data, 256,
                          DS_BAD_ID_CRC);
    disc_track_scan(&track);
}

static void same(const disc_track_t *a, const disc_track_t *b)
{
    CHECK(a->len == b->len);
    CHECK(memcmp(a->bytes, b->bytes, a->len) == 0);
    CHECK(memcmp(a->flags, b->flags, a->len) == 0);
    CHECK(a->nsec == b->nsec);
    for (int i = 0; i < a->nsec && i < b->nsec; i++)
    {
        CHECK(a->sec[i].id_pos == b->sec[i].id_pos);
        CHECK(a->sec[i].r == b->sec[i].r && a->sec[i].n == b->sec[i].n);
        CHECK(a->sec[i].id_crc_ok == b->sec[i].id_crc_ok);
        CHECK(a->sec[i].data_crc_ok == b->sec[i].data_crc_ok);
        CHECK(a->sec[i].deleted == b->sec[i].deleted);
    }
}

static void test_cells(int enc)
{
    uint32_t n;

    build(enc);
    n = disc_track_to_cells(&track, bits, track.len * 16u);
    CHECK(n == track.len * 16u);
    CHECK(disc_track_from_cells(&back, bits, n, enc) == 0);
    same(&track, &back);
    CHECK(back.nsec == 3 && back.sec[1].deleted && !back.sec[1].data_crc_ok);
    CHECK(!back.sec[2].id_crc_ok);
}

static void test_known_words(void)
{
    disc_track_t t;
    uint8_t out[8];

    /* A1 with its missing clock is 4489, the MFM gap byte 4E is 4E4E's
     * encoding 0x9254, and an FM address mark FE is F57E. */
    disc_track_clear(&t, DISC_MFM);
    t.bytes[0] = 0xA1;
    t.flags[0] = DT_MARK;
    t.bytes[1] = 0x4E;
    t.len = 2;
    memset(out, 0, sizeof out);
    CHECK(disc_track_to_cells(&t, out, 32) == 32);
    /* Cells are stored earliest in the low bit, so the word reads
     * back by reversing each byte. */
    uint16_t w0 = 0;
    for (int i = 0; i < 16; i++)
        w0 = (uint16_t)((w0 << 1) | ((out[i >> 3] >> (i & 7)) & 1));
    CHECK(w0 == 0x4489);

    disc_track_clear(&t, DISC_FM);
    t.bytes[0] = 0xFE;
    t.flags[0] = DT_MARK;
    t.len = 1;
    memset(out, 0, sizeof out);
    CHECK(disc_track_to_cells(&t, out, 16) == 16);
    w0 = 0;
    for (int i = 0; i < 16; i++)
        w0 = (uint16_t)((w0 << 1) | ((out[i >> 3] >> (i & 7)) & 1));
    CHECK(w0 == 0xF57E);
}

static void test_c2_mark(void)
{
    disc_track_t t, r;
    uint8_t out[16];

    disc_track_clear(&t, DISC_MFM);
    for (int i = 0; i < 3; i++)
    {
        t.bytes[i] = 0xC2;
        t.flags[i] = DT_MARK;
    }
    t.bytes[3] = 0xFC;
    t.len = 4;
    memset(out, 0, sizeof out);
    CHECK(disc_track_to_cells(&t, out, 64) == 64);
    CHECK(disc_track_from_cells(&r, out, 64, DISC_MFM) == 0);
    CHECK(r.bytes[0] == 0xC2 && (r.flags[0] & DT_MARK) != 0u);
    CHECK((r.flags[2] & DT_MARK) != 0u);
}

static void test_file(int enc)
{
    static uint8_t file[2200000];
    disc_image_t img;
    disc_track_t t;
    size_t size = disc_hfe_create(file, sizeof file, 40, 2, enc);

    CHECK(size == disc_hfe_size(40, 2, enc));
    CHECK(disc_hfe_open(&img, file, size) == 0);
    file[12] = 0xF4u; /* 500 kbit/s */
    file[13] = 0x01u;
    CHECK(disc_hfe_open(&img, file, size) != 0);
    file[12] = 250u;
    file[13] = 0u;
    CHECK(disc_hfe_open(&img, file, size) == 0);
    CHECK(img.tracks == 40 && img.sides == 2 && img.enc == enc);
    CHECK(disc_image_load(&img, 5, 1, &t) == 0);
    CHECK(t.nsec == 0 && t.len == (enc == DISC_MFM ? DISC_MFM_LEN : DISC_FM_LEN));
    CHECK(disc_image_load(&img, 40, 0, &t) == -1);

    build(enc);
    CHECK(disc_image_store(&img, 7, 1, &track) == 0 && img.dirty);
    CHECK(disc_image_load(&img, 7, 1, &back) == 0);
    same(&track, &back);
    CHECK(disc_image_load(&img, 7, 0, &back) == 0 && back.nsec == 0);
    CHECK(disc_image_load(&img, 6, 1, &back) == 0 && back.nsec == 0);
    CHECK(disc_image_load(&img, 8, 1, &back) == 0 && back.nsec == 0);

    /* The file reopens with the track in it, and a read-only flag holds. */
    CHECK(disc_hfe_open(&img, file, size) == 0);
    CHECK(disc_image_load(&img, 7, 1, &back) == 0 && back.nsec == 3);
    file[8] = 1;
    CHECK(disc_hfe_open(&img, file, size) == 0 && !img.writable);
    CHECK(disc_image_store(&img, 7, 1, &track) == -1);
    file[0] = 'Z';
    CHECK(disc_hfe_open(&img, file, size) == -1);
}

/* Put a version 3 stream in side 0 of a track, making room for it. */
static void put_stream(uint8_t *file, int cyl, const uint8_t *stream,
                       unsigned n, unsigned room)
{
    uint8_t *e = file + 512 + 4u * (unsigned)cyl;
    unsigned off = (unsigned)(e[0] | (e[1] << 8)) * 512u;

    e[2] = (uint8_t)(2u * room);
    e[3] = (uint8_t)((2u * room) >> 8);
    for (unsigned b = 0; b * 256u < room; b++)
    {
        for (unsigned k = 0; k < 256u && b * 256u + k < room; k++)
        {
            file[off + b * 512u + k] = b * 256u + k < n ? stream[b * 256u + k]
                                                        : 0xF0u;
        }
    }
}

static void test_v3(void)
{
    static uint8_t file[2200000];
    static uint8_t stream[14000];
    disc_image_t img;
    size_t size = disc_hfe_create(file, sizeof file, 40, 2, DISC_MFM);
    unsigned n = 0;
    unsigned cb;
    unsigned p = 20;
    unsigned w = 100;

    build(DISC_MFM);
    cb = disc_track_to_cells(&track, bits, track.len * 16u) / 8u;
    memcpy(file, "HXCHFEV3", 8);

    /* Rotated to the index, with a weak byte, nop and rate opcodes. */
    stream[n++] = 0xF0;
    stream[n++] = 0xF2;
    stream[n++] = 0x50;
    for (unsigned i = 2u * p; i < cb; i++)
    {
        if (i == 2u * w)
        {
            stream[n++] = 0xF4;
        }
        stream[n++] = bits[i];
    }
    stream[n++] = 0xF1;
    for (unsigned i = 0; i < 2u * p; i++)
    {
        stream[n++] = bits[i];
    }
    put_stream(file, 3, stream, n, 12520u);
    CHECK(disc_hfe_open(&img, file, size) == 0);
    CHECK(disc_image_load(&img, 3, 0, &back) == 0);
    track.flags[w] |= DT_WEAK;
    same(&track, &back);
    track.flags[w] &= (uint8_t)~DT_WEAK;

    /* A skip pair rebuilds the first byte from two nibbles. */
    n = 0;
    stream[n++] = 0xF3;
    stream[n++] = 4;
    stream[n++] = (uint8_t)((bits[0] & 0x0Fu) << 4 | 0x0A);
    stream[n++] = 0xF3;
    stream[n++] = 4;
    stream[n++] = (uint8_t)((bits[0] & 0xF0u) | 0x05);
    for (unsigned i = 1; i < cb; i++)
    {
        stream[n++] = bits[i];
    }
    put_stream(file, 4, stream, n, 12520u);
    CHECK(disc_image_load(&img, 4, 0, &back) == 0);
    same(&track, &back);

    /* Writing a version 3 track stores plain cells that read back. */
    CHECK(disc_image_store(&img, 3, 0, &track) == 0);
    CHECK(disc_image_load(&img, 3, 0, &back) == 0);
    same(&track, &back);
}

int main(void)
{
    test_c2_mark();
    test_cells(DISC_MFM);
    test_cells(DISC_FM);
    test_known_words();
    test_file(DISC_MFM);
    test_file(DISC_FM);
    test_v3();
    if (failures != 0)
    {
        printf("disc_hfe: %d failures\n", failures);
        return 1;
    }
    printf("disc_hfe: all tests passed\n");
    return 0;
}
