#include "disc_image.h"
#include "disc_track.h"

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

static void crc_known_value(void)
{
    /* CRC-CCITT of "123456789" from 0xFFFF is 0x29B1. */
    uint16_t crc = 0xFFFFu;

    for (const char *p = "123456789"; *p != '\0'; p++)
    {
        crc = disc_crc_step(crc, (uint8_t)*p);
    }
    CHECK(crc == 0x29B1u);
}

static void standard_track(int enc, int sectors, int n)
{
    uint8_t data[1024];

    disc_track_clear(&track, enc);
    disc_track_put(&track, enc == DISC_MFM ? 0x4Eu : 0xFFu, 0u, 40u);
    for (int r = 0; r < sectors; r++)
    {
        memset(data, 0x10 + r, sizeof(data));
        CHECK(disc_track_add_sector(&track, 5u, 0u, (uint8_t)r, (uint8_t)n,
                                    DISC_DAM, data, sizeof(data), 0u) == 0);
    }
    disc_track_scan(&track);
}

static void scan_standard(void)
{
    standard_track(DISC_FM, 10, 1);
    CHECK(track.nsec == 10);
    for (int r = 0; r < 10; r++)
    {
        const disc_idam_t *s = &track.sec[r];

        CHECK(s->c == 5 && s->h == 0 && s->r == r && s->n == 1);
        CHECK(s->id_crc_ok && s->data_crc_ok && !s->deleted);
        CHECK(s->data_len == 256u);
        CHECK(track.bytes[s->dam_pos + 1u] == 0x10 + r);
    }

    standard_track(DISC_MFM, 16, 1);
    CHECK(track.nsec == 16);
    CHECK(track.sec[15].r == 15 && track.sec[15].data_crc_ok);
    CHECK(track.flags[track.sec[0].id_pos - 1u] == DT_MARK);
}

static void bad_and_deleted(void)
{
    uint8_t data[256] = {0};

    disc_track_clear(&track, DISC_FM);
    CHECK(disc_track_add_sector(&track, 0u, 0u, 0u, 1u, DISC_DAM, data, 256u,
                                DS_BAD_ID_CRC) == 0);
    CHECK(disc_track_add_sector(&track, 0u, 0u, 1u, 1u, DISC_DDAM, data, 256u,
                                0u) == 0);
    CHECK(disc_track_add_sector(&track, 0u, 0u, 2u, 1u, DISC_DAM, data, 256u,
                                DS_BAD_DATA_CRC) == 0);
    CHECK(disc_track_add_sector(&track, 0u, 0u, 2u, 1u, DISC_DAM, data, 256u,
                                DS_NO_DATA) == 0);
    disc_track_scan(&track);
    CHECK(track.nsec == 4);
    CHECK(!track.sec[0].id_crc_ok && track.sec[0].data_crc_ok);
    CHECK(track.sec[1].deleted && track.sec[1].data_crc_ok);
    CHECK(track.sec[2].id_crc_ok && !track.sec[2].data_crc_ok);
    CHECK(track.sec[3].dam_pos == 0u);
}

static void size_code_differs(void)
{
    /* A 512-byte field under a header that says 256 bytes. */
    uint8_t data[512];

    memset(data, 0x77, sizeof(data));
    disc_track_clear(&track, DISC_MFM);
    CHECK(disc_track_add_sector(&track, 1u, 0u, 3u, 2u, DISC_DAM, data, 512u,
                                0u) == 0);
    track.bytes[track.sec[0].id_pos + 4u] = 1u;
    disc_track_scan(&track);
    CHECK(track.nsec == 1);
    CHECK(track.sec[0].n == 1u && !track.sec[0].id_crc_ok);
}

static void next_idam_wraps(void)
{
    standard_track(DISC_FM, 10, 1);
    CHECK(disc_track_next_idam(&track, 0u) == 0);
    CHECK(disc_track_next_idam(&track, track.sec[3].id_pos) == 3);
    CHECK(disc_track_next_idam(&track, track.sec[3].id_pos + 1u) == 4);
    CHECK(disc_track_next_idam(&track, track.len - 1u) == 0);
    disc_track_clear(&track, DISC_FM);
    CHECK(disc_track_next_idam(&track, 0u) == -1);
}

static void overflow_refused(void)
{
    uint8_t data[1024] = {0};

    disc_track_clear(&track, DISC_FM);
    for (int r = 0; r < 4; r++)
    {
        CHECK(disc_track_add_sector(&track, 0u, 0u, (uint8_t)r, 3u, DISC_DAM,
                                    data, sizeof(data), 0u) == (r < 2 ? 0 : -1));
    }
    CHECK(disc_flux_decode(&track, DISC_FM, data, sizeof(data)) == -1);
}

static uint8_t disc[2 * 3 * 10 * 256];
static disc_image_t image;

static void sector_image_load(void)
{
    for (size_t i = 0; i < sizeof(disc); i++)
    {
        disc[i] = (uint8_t)(i * 7u);
    }
    disc_image_sector_init(&image, disc, sizeof(disc), DISC_FM, 2, 3, 10, 256);
    CHECK(disc_image_load(&image, 1, 1, &track) == 0);
    disc_track_scan(&track);
    CHECK(track.nsec == 10);
    for (int i = 0; i < 10; i++)
    {
        CHECK(track.sec[i].r == i && track.sec[i].c == 1 && track.sec[i].h == 0);
        CHECK(track.sec[i].id_crc_ok && track.sec[i].data_crc_ok);
        CHECK(track.sec[i].id_pos ==
              6u + (uint32_t)i * track.len / 10u);
    }
    CHECK(memcmp(track.bytes + track.sec[4].dam_pos + 1u,
                 disc + ((1u * 2u + 1u) * 10u + 4u) * 256u, 256) == 0);
    CHECK(disc_image_load(&image, 3, 0, &track) == -1);
}

static void sector_image_store(void)
{
    uint8_t copy[sizeof(disc)];

    memcpy(copy, disc, sizeof(disc));
    disc_image_load(&image, 2, 0, &track);
    disc_track_scan(&track);
    CHECK(disc_image_store(&image, 2, 0, &track) == 0);
    CHECK(image.dirty == 1 && memcmp(copy, disc, sizeof(disc)) == 0);
    track.bytes[track.sec[2].dam_pos + 5u] ^= 0xFFu;
    {
        uint32_t m = track.sec[2].dam_pos;
        uint16_t crc = disc_crc_step(0xFFFFu, track.bytes[m]);

        for (uint32_t i = 1; i <= 256u; i++)
        {
            crc = disc_crc_step(crc, track.bytes[m + i]);
        }
        track.bytes[m + 257u] = (uint8_t)(crc >> 8);
        track.bytes[m + 258u] = (uint8_t)crc;
    }
    disc_track_scan(&track);
    CHECK(disc_image_store(&image, 2, 0, &track) == 0);
    CHECK(disc[(2u * 2u * 10u + 2u) * 256u + 4u] ==
          (uint8_t)(copy[(2u * 2u * 10u + 2u) * 256u + 4u] ^ 0xFFu));
}

static void sector_image_shape(void)
{
    disc_track_t t;

    disc_image_load(&image, 0, 0, &track);
    disc_track_scan(&track);
    t = track;
    t.sec[3].deleted = 1;
    CHECK(disc_image_store(&image, 0, 0, &t) == DISC_SHAPE);
    t = track;
    t.sec[3].data_crc_ok = 0;
    CHECK(disc_image_store(&image, 0, 0, &t) == DISC_SHAPE);
    t = track;
    t.sec[3].r = t.sec[4].r;
    CHECK(disc_image_store(&image, 0, 0, &t) == DISC_SHAPE);
    t = track;
    t.nsec = 9;
    CHECK(disc_image_store(&image, 0, 0, &t) == DISC_SHAPE);
    image.writable = 0;
    CHECK(disc_image_store(&image, 0, 0, &track) == -1);
    image.writable = 1;
}

static void mfm_sector_image(void)
{
    static uint8_t adfs[2 * 2 * 16 * 256];

    disc_image_sector_init(&image, adfs, sizeof(adfs), DISC_MFM, 2, 2, 16, 256);
    CHECK(disc_image_load(&image, 1, 1, &track) == 0);
    disc_track_scan(&track);
    CHECK(track.nsec == 16 && track.sec[5].h == 1 && track.sec[5].n == 1);
    CHECK(track.sec[15].data_crc_ok);
    CHECK(disc_image_store(&image, 1, 1, &track) == 0);
}

int main(void)
{
    crc_known_value();
    scan_standard();
    bad_and_deleted();
    size_code_differs();
    next_idam_wraps();
    overflow_refused();
    sector_image_load();
    sector_image_store();
    sector_image_shape();
    mfm_sector_image();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("disc track tests passed\n");
    return 0;
}
