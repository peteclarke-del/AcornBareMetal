#include "i8271.h"

#include "track_build.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRACKS 80
#define SSD_SIZE (TRACKS * I8271_TRACK_SIZE)

static int failures;
static uint64_t now;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static uint8_t pattern(int side, int track, int sector, int i)
{
    return (uint8_t)(side * 97 + track * 31 + sector * 7 + i);
}

static void fill(uint8_t *img, int sides)
{
    for (int t = 0; t < TRACKS; t++)
        for (int s = 0; s < sides; s++)
            for (int r = 0; r < I8271_SECTORS; r++)
                for (int i = 0; i < (int)I8271_SECTOR_SIZE; i++)
                    img[((t * sides + s) * I8271_SECTORS + r) * 256 + i] =
                        pattern(s, t, r, i);
}

static void command(i8271_t *f, uint8_t cmd, const uint8_t *p, int n)
{
    i8271_write(f, 0, cmd, now);
    for (int i = 0; i < n; i++)
        i8271_write(f, 1, p[i], now);
}

/* Service INTs as the DFS NMI handler does until a result arrives. Reads
 * fill 'in', writes take bytes from 'out'. Returns the result code. */
static int transfer(i8271_t *f, uint8_t *in, const uint8_t *out, size_t *n)
{
    size_t count = 0;
    uint64_t limit = now + 20u * 400000u;

    while (now < limit)
    {
        now += 16;
        i8271_run(f, now);
        if (!i8271_irq(f))
            continue;
        uint8_t st = i8271_read(f, 0, now);
        if (st & 0x04u)
        {
            if (out != NULL)
                i8271_write(f, 4, out[count], now);
            else if (in != NULL)
                in[count] = i8271_read(f, 4, now);
            else
                (void)i8271_read(f, 4, now);
            count++;
        }
        else if (st & 0x10u)
        {
            if (n != NULL)
                *n = count;
            return i8271_read(f, 1, now);
        }
    }
    return -1;
}

static void specify(i8271_t *f)
{
    static const uint8_t p[4] = {0x0D, 0x0C, 0x0A, 0x0F};
    command(f, 0x75, p, 4);
}

static void test_read(void)
{
    static uint8_t img[SSD_SIZE];
    uint8_t buf[1024];
    size_t n = 0;
    i8271_t f;

    fill(img, 1);
    i8271_init(&f);
    CHECK(i8271_insert(&f, 0, img, sizeof img, 1, 0) == 0);
    specify(&f);

    const uint8_t p[3] = {5, 2, 0x23};
    CHECK(f.commands == 0);
    command(&f, 0x53, p, 3);
    CHECK(f.commands == 1);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00);
    CHECK(n == 768);
    int ok = 1;
    for (int r = 0; r < 3; r++)
        for (int i = 0; i < 256; i++)
            ok &= buf[r * 256 + i] == pattern(0, 5, 2 + r, i);
    CHECK(ok);
    CHECK(!i8271_irq(&f));

    const uint8_t q[3] = {5, 10, 0x21};
    command(&f, 0x53, q, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x18);

    const uint8_t w[3] = {5, 0, 0x21};
    command(&f, 0x4B, w, 3);
    CHECK(transfer(&f, NULL, buf, &n) == 0x12);
    CHECK(!f.drive[0].dirty);

    command(&f, 0x93, p, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x10);
}

static void test_write_and_seek(void)
{
    static uint8_t img[SSD_SIZE];
    uint8_t out[512], in[512];
    size_t n = 0;
    i8271_t f;

    fill(img, 1);
    i8271_init(&f);
    i8271_insert(&f, 1, img, sizeof img, 1, 1);
    specify(&f);
    for (int i = 0; i < 512; i++)
        out[i] = (uint8_t)(255 - i);

    const uint8_t p[3] = {39, 8, 0x22};
    command(&f, 0x8B, p, 3);
    CHECK(transfer(&f, NULL, out, &n) == 0x00);
    CHECK(n == 512);
    CHECK(f.drive[1].dirty);
    CHECK(memcmp(img + (39 * 10 + 8) * 256, out, 512) == 0);
    CHECK(img[(39 * 10 + 7) * 256 + 255] == pattern(0, 39, 7, 255));

    command(&f, 0x93, p, 3);
    CHECK(transfer(&f, in, NULL, &n) == 0x00);
    CHECK(memcmp(in, out, 512) == 0);

    const uint8_t s0[1] = {0};
    command(&f, 0xA9, s0, 1);
    CHECK(transfer(&f, NULL, NULL, NULL) == 0x00);
    CHECK(f.drive[1].head == 0);
    command(&f, 0xAC, NULL, 0);
    CHECK((i8271_read(&f, 0, now) & 0x10u) != 0);
    uint8_t st = i8271_read(&f, 1, now);
    CHECK((st & 0x40u) != 0);
    CHECK((st & 0x02u) != 0);
    CHECK((st & 0x04u) == 0);
}

static void test_side_and_ids(void)
{
    static uint8_t img[2 * SSD_SIZE];
    uint8_t buf[256];
    size_t n = 0;
    i8271_t f;

    fill(img, 2);
    i8271_init(&f);
    i8271_insert(&f, 0, img, sizeof img, 2, 1);
    specify(&f);

    const uint8_t side1[2] = {0x23, 0x20};
    command(&f, 0x7A, side1, 2);
    const uint8_t p[3] = {12, 4, 0x21};
    command(&f, 0x53, p, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00);
    CHECK(buf[0] == pattern(1, 12, 4, 0) && buf[255] == pattern(1, 12, 4, 255));

    const uint8_t id[3] = {12, 0, 3};
    command(&f, 0x5B, id, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00);
    CHECK(n == 12);
    CHECK(buf[0] == 12 && buf[2] == 0 && buf[3] == 1 && buf[6] == 1 &&
          buf[10] == 2);

    uint8_t ids[40];
    for (int r = 0; r < 10; r++)
    {
        ids[r * 4] = 20;
        ids[r * 4 + 1] = 0;
        ids[r * 4 + 2] = (uint8_t)r;
        ids[r * 4 + 3] = 1;
    }
    const uint8_t fmt[5] = {20, 21, 0x2A, 0, 16};
    command(&f, 0x63, fmt, 5);
    CHECK(transfer(&f, NULL, ids, &n) == 0x00);
    CHECK(n == 40);
    CHECK(img[(20 * 2 + 1) * 2560] == 0xE5 &&
          img[(20 * 2 + 1) * 2560 + 2559] == 0xE5);
    CHECK(img[(20 * 2) * 2560] == pattern(0, 20, 0, 0));

    const uint8_t rd[1] = {0x23};
    command(&f, 0x7D, rd, 1);
    CHECK(i8271_read(&f, 1, now) == 0x60);
}

static void test_short_image(void)
{
    static uint8_t img[3000];
    uint8_t buf[256];
    size_t n = 0;
    i8271_t f;

    memset(img, 0x5A, sizeof img);
    i8271_init(&f);
    i8271_insert(&f, 0, img, sizeof img, 1, 0);
    CHECK(f.drive[0].tracks == 2);
    const uint8_t p[3] = {1, 1, 0x21};
    command(&f, 0x53, p, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00);
    CHECK(buf[0] == 0x5A && buf[255] == 0x00);
    const uint8_t q[3] = {2, 0, 0x21};
    command(&f, 0x53, q, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x18);
    const uint8_t id[3] = {2, 0, 1};
    command(&f, 0x5B, id, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x18);
    const uint8_t v[3] = {1, 0, 0x22};
    command(&f, 0x5F, v, 3);
    CHECK(transfer(&f, NULL, NULL, &n) == 0x00);
    CHECK(n == 0);
}

static void test_seek_and_status(void)
{
    static uint8_t img[SSD_SIZE];
    i8271_t f;

    i8271_init(&f);
    CHECK(i8271_insert(&f, 1, img, sizeof img, 1, 0) == 0);
    CHECK(i8271_insert(&f, 2, img, sizeof img, 1, 0) == -1);
    specify(&f);

    const uint8_t s20[1] = {20};
    command(&f, 0xA9, s20, 1);
    CHECK((i8271_read(&f, 0, now) & 0x80u) != 0);
    CHECK(transfer(&f, NULL, NULL, NULL) == 0x00);
    CHECK(f.drive[1].head == 20);
    CHECK(!i8271_irq(&f));

    command(&f, 0xAC, NULL, 0);
    CHECK((i8271_read(&f, 0, now) & 0x10u) != 0);
    uint8_t st = i8271_read(&f, 1, now);
    CHECK((st & 0x40u) != 0 && (st & 0x08u) != 0);
    CHECK((st & 0x02u) == 0 && (st & 0x04u) == 0);

    const uint8_t s0[1] = {0};
    command(&f, 0xA9, s0, 1);
    CHECK(transfer(&f, NULL, NULL, NULL) == 0x00);
    CHECK(f.drive[1].head == 0);
    command(&f, 0xAC, NULL, 0);
    CHECK((i8271_read(&f, 1, now) & 0x02u) != 0);

    const uint8_t wr[2] = {0x23, 0x20};
    command(&f, 0x7A, wr, 2);
    const uint8_t rd[1] = {0x23};
    command(&f, 0x7D, rd, 1);
    CHECK(i8271_read(&f, 1, now) == 0x20);
}

static void test_protected_track(void)
{
    static mem_disc_t m;
    uint8_t buf[1024];
    size_t n = 0;
    i8271_t f;

    mem_disc_odd(&m);
    i8271_init(&f);
    CHECK(i8271_insert_image(&f, 0, &m.img, 1) == 0);
    specify(&f);

    /* A deleted sector ends the command with its data and result 0x20. */
    const uint8_t one[3] = {5, 2, 0x21};
    command(&f, 0x53, one, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x20 && n == 256 && buf[0] == 0xA5);

    const uint8_t crc[3] = {5, 3, 0x21};
    command(&f, 0x53, crc, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x0E && n == 256);

    /* A header with a bad CRC is never found. */
    const uint8_t bad[3] = {5, 4, 0x21};
    command(&f, 0x53, bad, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x18);

    const uint8_t run[3] = {5, 1, 0x24};
    command(&f, 0x53, run, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x20 && n == 512);

    /* Read ID returns the headers as recorded and stops at a bad one. */
    const uint8_t ids[3] = {5, 0, 4};
    command(&f, 0x5B, ids, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x0E && n == 16);
    CHECK(buf[0] == 5 && buf[2] == 1 && buf[6] == 2 && buf[10] == 3 &&
          buf[14] == 4 && buf[15] == 1);

    /* Verify reads nothing out but reports what a read would. */
    command(&f, 0x5F, crc, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x0E && n == 0);
    command(&f, 0x5F, one, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x20 && n == 0);

    /* Write deleted data lays the deleted mark and a good CRC; a plain
     * write over it puts the normal mark back. */
    static uint8_t fill33[256];
    memset(fill33, 0x33, sizeof fill33);
    command(&f, 0x4F, crc, 3);
    CHECK(transfer(&f, NULL, fill33, &n) == 0x00 && n == 256);
    CHECK(m.stores == 1 && f.drive[0].dirty);
    command(&f, 0x53, crc, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x20 && buf[0] == 0x33 && buf[255] == 0x33);
    command(&f, 0x4B, crc, 3);
    CHECK(transfer(&f, NULL, fill33, &n) == 0x00);
    command(&f, 0x53, crc, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00 && buf[0] == 0x33);
}

static void test_format_track(void)
{
    static uint8_t img[SSD_SIZE];
    static mem_disc_t m;
    uint8_t buf[1024];
    size_t n = 0;
    i8271_t f;

    fill(img, 1);
    i8271_init(&f);
    i8271_insert(&f, 0, img, sizeof img, 1, 1);
    specify(&f);

    /* A standard 10 sector track lands in the sector image. */
    uint8_t ids[40];
    for (int r = 0; r < 10; r++)
    {
        ids[r * 4] = 4;
        ids[r * 4 + 1] = 0;
        ids[r * 4 + 2] = (uint8_t)r;
        ids[r * 4 + 3] = 1;
    }
    const uint8_t fp[5] = {4, 0x10, 0x2A, 0x10, 0x10};
    command(&f, 0x63, fp, 5);
    CHECK(transfer(&f, NULL, ids, &n) == 0x00 && n == 40);
    CHECK(img[4 * 2560 + 3 * 256] == 0xE5 && img[4 * 2560 + 2559] == 0xE5);
    CHECK(img[3 * 2560] == pattern(0, 3, 0, 0) && f.drive[0].dirty);
    const uint8_t rd[3] = {4, 9, 0x21};
    command(&f, 0x53, rd, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00 && buf[0] == 0xE5);

    /* Five sectors of 512 with their own numbering are kept as recorded. */
    mem_disc_init(&m, DISC_FM, 7);
    mem_disc_ready(&m);
    i8271_insert_image(&f, 1, &m.img, 1);
    now += DISC_CHANGE_TIME;
    for (int r = 0; r < 5; r++)
    {
        ids[r * 4] = 7;
        ids[r * 4 + 1] = 0;
        ids[r * 4 + 2] = (uint8_t)(10 + r);
        ids[r * 4 + 3] = 2;
    }
    const uint8_t fq[5] = {7, 0x10, 0x45, 0x10, 0x10};
    command(&f, 0xA3, fq, 5);
    CHECK(transfer(&f, NULL, ids, &n) == 0x00 && n == 20);
    CHECK(m.stores == 1 && m.track.nsec == 5 && m.track.sec[3].r == 13 &&
          m.track.sec[3].data_crc_ok && m.track.bytes[m.track.sec[3].dam_pos + 1] == 0xE5);
    const uint8_t rq[3] = {7, 13, 0x41};
    command(&f, 0x93, rq, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00 && n == 512 && buf[511] == 0xE5);
}

static void test_size_mismatch(void)
{
    static mem_disc_t m;
    static uint8_t data[512];
    uint8_t buf[1024];
    size_t n = 0;
    i8271_t f;

    for (int i = 0; i < 512; i++)
        data[i] = (uint8_t)i;
    mem_disc_init(&m, DISC_FM, 3);
    disc_track_add_sector(&m.track, 3, 0, 0, 2, DISC_DAM, data, 512, 0);
    mem_disc_ready(&m);
    i8271_init(&f);
    i8271_insert_image(&f, 0, &m.img, 1);
    specify(&f);

    /* The header says 512; a read of 256 delivers 256 and fails the CRC. */
    const uint8_t half[3] = {3, 0, 0x21};
    command(&f, 0x53, half, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x0E && n == 256 && buf[255] == 255);
    const uint8_t full[3] = {3, 0, 0x41};
    command(&f, 0x53, full, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00 && n == 512 && buf[511] == 255);
}

static void test_weak_byte(void)
{
    static mem_disc_t m;
    static uint8_t data[256];
    uint8_t a[256];
    uint8_t b[256];
    size_t n = 0;
    i8271_t f;

    mem_disc_init(&m, DISC_FM, 3);
    disc_track_add_sector(&m.track, 3, 0, 0, 1, DISC_DAM, data, 256, 0);
    mem_disc_ready(&m);
    m.track.flags[m.track.sec[0].dam_pos + 1u + 10u] |= DT_WEAK;
    i8271_init(&f);
    i8271_insert_image(&f, 0, &m.img, 1);
    specify(&f);

    /* A weak byte reads differently each time, and its neighbours do not. */
    const uint8_t one[3] = {3, 0, 0x21};
    command(&f, 0x53, one, 3);
    CHECK(transfer(&f, a, NULL, &n) == 0x00 && n == 256);
    command(&f, 0x53, one, 3);
    CHECK(transfer(&f, b, NULL, &n) == 0x00 && n == 256);
    CHECK(a[10] != b[10] && a[9] == b[9] && a[11] == b[11]);
}

static uint8_t drive_status(i8271_t *f, int drive)
{
    command(f, drive == 0 ? 0x6C : 0xAC, NULL, 0);
    now += 16;
    i8271_run(f, now);
    return i8271_read(f, 1, now);
}

/* A changed disc leaves the drive not ready for the change window, drops the
 * track read from the old disc, and ends a command running on it. */
static void test_media_change(void)
{
    static uint8_t a[SSD_SIZE], b[SSD_SIZE];
    uint8_t buf[256];
    size_t n = 0;
    i8271_t f;

    fill(a, 1);
    fill(b, 1);
    b[0] ^= 0xFF;
    i8271_init(&f);
    now = 400000;
    i8271_insert(&f, 0, a, sizeof a, 1, 1);
    specify(&f);
    CHECK((drive_status(&f, 0) & 0x04) != 0);

    const uint8_t rd[3] = {0, 0, 0x21};
    command(&f, 0x53, rd, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00 && buf[0] == a[0]);

    i8271_eject(&f, 0);
    CHECK((drive_status(&f, 0) & 0x04) == 0);
    i8271_insert(&f, 0, b, sizeof b, 1, 1);
    CHECK((drive_status(&f, 0) & 0x04) == 0);
    command(&f, 0x53, rd, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x10);

    /* However late the first look comes, it still reports the change. */
    now += 10u * DISC_CHANGE_TIME;
    CHECK((drive_status(&f, 0) & 0x04) == 0);
    CHECK((drive_status(&f, 0) & 0x04) != 0);
    command(&f, 0x53, rd, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00 && buf[0] == b[0]);

    /* A swap with no gap between eject and insert is the same. */
    i8271_eject(&f, 0);
    i8271_insert(&f, 0, a, sizeof a, 1, 1);
    CHECK((drive_status(&f, 0) & 0x04) == 0);
    now += DISC_CHANGE_TIME;
    command(&f, 0x53, rd, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00 && buf[0] == a[0]);

    /* A command running when the disc goes ends not ready. */
    command(&f, 0x53, rd, 3);
    i8271_eject(&f, 0);
    CHECK(transfer(&f, buf, NULL, &n) == 0x10);

    /* A change drops the old disc's dirty flag and leaves the new disc clean. */
    f.drive[0].dirty = 1;
    i8271_eject(&f, 0);
    CHECK(!i8271_take_dirty(&f, 0));
    f.drive[0].dirty = 1;
    i8271_insert(&f, 0, b, sizeof b, 1, 1);
    CHECK(!i8271_take_dirty(&f, 0));

    /* A disc present at start-up is ready at once. */
    i8271_init(&f);
    now = 0;
    i8271_insert(&f, 1, a, sizeof a, 1, 1);
    CHECK((drive_status(&f, 1) & 0x40) != 0);
}

/* The same on drive 1: drive 0's track stays, a break inside the window
 * keeps it, and a restarted clock drops it. A write on its way is dropped
 * and never lands on the new disc. */
static void test_media_change_more(void)
{
    static uint8_t a[SSD_SIZE], b[SSD_SIZE], c[SSD_SIZE];
    uint8_t buf[256];
    size_t n = 0;
    i8271_t f;
    const uint8_t rd0[3] = {0, 0, 0x21};
    const uint8_t wr0[3] = {0, 0, 0x21};

    fill(a, 1);
    fill(b, 1);
    fill(c, 1);
    b[0] ^= 0xFF;
    i8271_init(&f);
    now = 400000;
    i8271_insert(&f, 0, c, sizeof c, 1, 1);
    i8271_insert(&f, 1, a, sizeof a, 1, 1);
    specify(&f);
    now += DISC_CHANGE_TIME;
    command(&f, 0x53, rd0, 3);
    CHECK(transfer(&f, buf, NULL, &n) == 0x00 && buf[0] == c[0]);
    CHECK(f.trk_valid && f.trk_unit == 0);

    /* Drive 1 changes: drive 0 keeps its track and stays ready. */
    i8271_eject(&f, 1);
    CHECK(f.trk_valid);
    i8271_insert(&f, 1, b, sizeof b, 1, 1);
    CHECK((drive_status(&f, 0) & 0x04) != 0);
    CHECK((drive_status(&f, 1) & 0x40) == 0);
    now += DISC_CHANGE_TIME;
    CHECK((drive_status(&f, 1) & 0x40) == 0);
    CHECK((drive_status(&f, 1) & 0x40) != 0);
    CHECK((drive_status(&f, 0) & 0x04) != 0);

    /* A reset inside the window does not end it. */
    i8271_eject(&f, 0);
    i8271_insert(&f, 0, a, sizeof a, 1, 1);
    i8271_reset(&f);
    CHECK((drive_status(&f, 0) & 0x04) == 0);
    now += DISC_CHANGE_TIME;
    CHECK((drive_status(&f, 0) & 0x04) == 0);
    CHECK((drive_status(&f, 0) & 0x04) != 0);

    /* A restarted clock drops a window held in the old time base. */
    now += 1000;
    i8271_eject(&f, 0);
    i8271_insert(&f, 0, a, sizeof a, 1, 1);
    now = 0;
    i8271_clock_reset(&f);
    CHECK((drive_status(&f, 0) & 0x04) != 0);

    /* A write waiting for its data when the disc goes writes nothing to the
     * disc that replaces it. */
    now = 400000;
    i8271_clock_reset(&f);
    i8271_eject(&f, 0);
    i8271_insert(&f, 0, a, sizeof a, 1, 1);
    now += DISC_CHANGE_TIME;
    command(&f, 0x4B, wr0, 3);
    for (int i = 0; i < 100000 && (i8271_read(&f, 0, now) & 0x04u) == 0u; i++)
    {
        now += 16;
        i8271_run(&f, now);
    }
    i8271_write(&f, 4, 0x55, now);
    i8271_eject(&f, 0);
    i8271_insert(&f, 0, b, sizeof b, 1, 1);
    now += DISC_CHANGE_TIME;
    for (int i = 0; i < 40000; i++)
    {
        now += 16;
        i8271_run(&f, now);
    }
    CHECK(!i8271_take_dirty(&f, 0));
    CHECK(b[0] == (uint8_t)(pattern(0, 0, 0, 0) ^ 0xFF));
    CHECK(a[0] == pattern(0, 0, 0, 0));
}

/* A command the chip does not carry out is counted, and the count survives
 * a reset. */
static void test_unhandled(void)
{
    i8271_t f;

    i8271_init(&f);
    CHECK(f.unhandled == 0);
    command(&f, 0x41, NULL, 0);
    now += 400000u;
    i8271_run(&f, now);
    CHECK(f.unhandled == 1 && f.unhandled_cmd == 0x01);
    i8271_reset(&f);
    CHECK(f.unhandled == 1 && f.unhandled_cmd == 0x01);
}

int main(void)
{
    test_unhandled();
    test_seek_and_status();
    test_read();
    test_write_and_seek();
    test_side_and_ids();
    test_short_image();
    test_protected_track();
    test_size_mismatch();
    test_format_track();
    test_weak_byte();
    test_media_change();
    test_media_change_more();
    if (failures == 0)
        printf("i8271: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
