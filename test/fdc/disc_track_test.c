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

int main(void)
{
    crc_known_value();
    scan_standard();
    bad_and_deleted();
    size_code_differs();
    next_idam_wraps();
    overflow_refused();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("disc track tests passed\n");
    return 0;
}
