#include "disc_fsd.h"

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

static uint8_t file[8192];
static size_t len;

static void put(unsigned v)
{
    file[len++] = (uint8_t)v;
}

static void sector(unsigned c, unsigned h, unsigned r, unsigned n,
                   unsigned actual, unsigned err, unsigned fill)
{
    put(c);
    put(h);
    put(r);
    put(n);
    put(actual);
    put(err);
    for (unsigned i = 0; i < 128u << actual; i++)
    {
        put(fill + i);
    }
}

static void build(void)
{
    memcpy(file, "FSD\x01\x02\x03\x04\x05", 8);
    len = 8;
    put('D');
    put(0);
    put(3); /* last track */
    put(0); /* track 0, three sectors */
    put(3);
    put(0xFF);
    sector(0, 0, 0, 1, 1, 0x00, 0x10);
    sector(0, 0, 1, 1, 1, 0x20, 0x20);
    sector(0, 0, 2, 1, 1, 0x0E, 0x30);
    put(1); /* track 1 unformatted */
    put(0);
    put(2); /* track 2, a CRC error and a short sector */
    put(2);
    put(0xFF);
    sector(2, 0, 0, 1, 1, 0x0E, 0x40);
    sector(2, 0, 1, 2, 1, 0x00, 0x50);
    put(3); /* track 3 unreadable */
    put(2);
    put(0x00);
    for (unsigned r = 0; r < 2; r++)
    {
        put(3);
        put(0);
        put(r);
        put(1);
    }
}

static void test_tracks(void)
{
    static disc_track_t t;
    disc_image_t img;
    unsigned at;

    build();
    CHECK(disc_fsd_open(&img, file, len) == 0);
    CHECK(img.tracks == 4 && img.sides == 1 && img.enc == DISC_FM &&
          !img.writable);

    CHECK(disc_image_load(&img, 0, 0, &t) == 0 && t.nsec == 3);
    CHECK(t.sec[0].r == 0 && t.sec[0].n == 1 && t.sec[0].data_crc_ok &&
          !t.sec[0].deleted);
    at = t.sec[0].dam_pos + 1u;
    CHECK(t.bytes[at] == 0x10 && t.bytes[at + 255u] == 0x0F);
    CHECK(t.sec[1].deleted && t.sec[1].data_crc_ok);
    CHECK(!t.sec[2].data_crc_ok);
    at = t.sec[2].dam_pos + 1u;
    CHECK((t.flags[at + 23u] & DT_WEAK) == 0 &&
          (t.flags[at + 24u] & DT_WEAK) != 0);

    CHECK(disc_image_load(&img, 1, 0, &t) == 0 && t.nsec == 0);

    CHECK(disc_image_load(&img, 2, 0, &t) == 0 && t.nsec == 2);
    CHECK(!t.sec[0].data_crc_ok && (t.flags[t.sec[0].dam_pos + 25u] & DT_WEAK) == 0);
    CHECK(t.sec[1].n == 2 && t.sec[1].data_crc_ok);
    at = t.sec[1].dam_pos + 1u;
    CHECK(t.bytes[at] == 0x50 && t.bytes[at + 300u] == 0);

    CHECK(disc_image_load(&img, 3, 0, &t) == 0 && t.nsec == 2);
    CHECK(t.bytes[t.sec[1].dam_pos + 1u] == 0xE5);

    CHECK(disc_image_load(&img, 4, 0, &t) == -1);
    CHECK(disc_image_load(&img, 0, 1, &t) == -1);
    CHECK(disc_image_store(&img, 0, 0, &t) == -1);
}

static void test_packed(void)
{
    static disc_track_t t;
    disc_image_t img;

    memcpy(file, "FSD\x01\x02\x03\x04\x05", 8);
    len = 8;
    put('D');
    put(0);
    put(0); /* last track */
    put(0); /* track 0, nine sectors */
    put(9);
    put(0xFF);
    for (unsigned r = 0; r < 9; r++)
    {
        sector(0, 0, r, r == 4 ? 2 : 1, r == 4 ? 2 : 1, 0x00, r);
    }
    CHECK(disc_fsd_open(&img, file, len) == 0);
    CHECK(disc_image_load(&img, 0, 0, &t) == 0 && t.nsec == 9);
    CHECK(t.sec[4].n == 2 && t.sec[4].data_crc_ok);
    CHECK(t.bytes[t.sec[8].dam_pos + 1u] == 8);
}

static void test_bad_files(void)
{
    disc_image_t img;

    build();
    CHECK(disc_fsd_open(&img, file, len - 3) == -1);
    build();
    file[0] = 'X';
    CHECK(disc_fsd_open(&img, file, len) == -1);
    build();
    file[10] = 9; /* last track beyond what the file holds */
    CHECK(disc_fsd_open(&img, file, len) == 0);
    build();
    put(0); /* bytes after the last track */
    CHECK(disc_fsd_open(&img, file, len) == -1);
    build();
    file[11] = 7; /* track number out of order */
    CHECK(disc_fsd_open(&img, file, len) == -1);
}

int main(void)
{
    test_tracks();
    test_packed();
    test_bad_files();
    if (failures != 0)
    {
        printf("disc_fsd: %d failures\n", failures);
        return 1;
    }
    printf("disc_fsd: all tests passed\n");
    return 0;
}
