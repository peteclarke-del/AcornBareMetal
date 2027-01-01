#include "wd1770.h"

#include "track_build.h"

#include <stdio.h>
#include <string.h>

#define TRACKS 80
#define REV 400000u
#define DFS_SIZE (TRACKS * 10 * 256)
#define ADL_SIZE (TRACKS * 2 * 16 * 256)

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

static void fill(uint8_t *img, int sides, int sectors)
{
    for (int t = 0; t < TRACKS; t++)
        for (int s = 0; s < sides; s++)
            for (int r = 0; r < sectors; r++)
                for (int i = 0; i < 256; i++)
                    img[((t * sides + s) * sectors + r) * 256 + i] =
                        pattern(s, t, r, i);
}

/* Service NMIs as a filing system does: DRQ moves one byte, INTRQ ends
 * the command. Returns the final status, or -1 on timeout. */
static int transfer(wd1770_t *f, uint8_t *in, const uint8_t *out, size_t *n,
                    size_t cap, uint64_t revs)
{
    size_t count = 0;
    uint64_t limit = now + revs * REV;

    while (now < limit)
    {
        now += 16;
        wd1770_run(f, now);
        if (f->drq)
        {
            if (out != NULL)
                wd1770_write(f, 3, count < cap ? out[count] : 0, now);
            else if (in != NULL && count < cap)
                in[count] = wd1770_read(f, 3, now);
            else
                (void)wd1770_read(f, 3, now);
            count++;
        }
        else if (f->intrq)
        {
            if (n != NULL)
                *n = count;
            return wd1770_read(f, 0, now);
        }
    }
    return -1;
}

static int command(wd1770_t *f, uint8_t cmd, uint8_t *in, const uint8_t *out,
                   size_t *n, size_t cap)
{
    wd1770_write(f, 0, cmd, now);
    return transfer(f, in, out, n, cap, 20);
}

static void seek(wd1770_t *f, int track)
{
    wd1770_write(f, 3, (uint8_t)track, now);
    CHECK(command(f, 0x10, NULL, NULL, NULL, 0) >= 0);
}

static void test_spinup_and_seek(void)
{
    static uint8_t img[DFS_SIZE];
    wd1770_t f;
    int st;

    fill(img, 1, 10);
    wd1770_init(&f);
    CHECK(wd1770_insert(&f, 0, img, sizeof img, 1, 10, 0, 1) == 0);
    wd1770_select(&f, 0, 0, 0, now);

    CHECK(f.commands == 0);
    uint64_t t0 = now;
    st = command(&f, 0x00, NULL, NULL, NULL, 0);
    CHECK(f.commands == 1);
    CHECK(now - t0 >= 5 * REV);
    CHECK((st & 0x81) == 0x80);
    CHECK((st & 0x20) != 0);
    CHECK((st & 0x04) != 0);
    CHECK(f.track == 0);

    t0 = now;
    wd1770_write(&f, 3, 30, now);
    st = command(&f, 0x14, NULL, NULL, NULL, 0);
    CHECK(now - t0 < 2 * REV);
    CHECK(f.track == 30 && f.drive[0].head == 30);
    CHECK((st & 0x14) == 0);

    st = command(&f, 0x5B, NULL, NULL, NULL, 0);
    CHECK(f.track == 31 && f.drive[0].head == 31);
    st = command(&f, 0x63, NULL, NULL, NULL, 0);
    CHECK(f.track == 31 && f.drive[0].head == 30);

    wd1770_write(&f, 1, 7, now);
    st = command(&f, 0x07, NULL, NULL, NULL, 0);
    CHECK(f.track == 0 && f.drive[0].head == 0);

    wd1770_write(&f, 1, 5, now);
    st = command(&f, 0x27, NULL, NULL, NULL, 0);
    CHECK((st & 0x10) != 0);

    now += 10 * REV;
    CHECK((wd1770_read(&f, 0, now) & 0x80) == 0);
}

static void test_read(void)
{
    static uint8_t img[DFS_SIZE];
    uint8_t buf[1024];
    size_t n = 0;
    wd1770_t f;
    int st;

    fill(img, 1, 10);
    wd1770_init(&f);
    wd1770_insert(&f, 1, img, sizeof img, 1, 10, 0, 0);
    wd1770_select(&f, 1, 0, 0, now);
    seek(&f, 5);

    wd1770_write(&f, 2, 2, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80);
    CHECK(n == 256);
    CHECK(buf[0] == pattern(0, 5, 2, 0) && buf[255] == pattern(0, 5, 2, 255));

    wd1770_write(&f, 2, 7, now);
    wd1770_write(&f, 0, 0x90, now);
    n = 0;
    for (size_t got = 0; got < 768;)
    {
        now += 16;
        wd1770_run(&f, now);
        if (f.drq)
            buf[got++] = wd1770_read(&f, 3, now);
    }
    wd1770_write(&f, 0, 0xD0, now);
    CHECK(!wd1770_nmi(&f));
    CHECK((wd1770_read(&f, 0, now) & 0x01) == 0);
    CHECK(buf[0] == pattern(0, 5, 7, 0) && buf[767] == pattern(0, 5, 9, 255));

    wd1770_write(&f, 2, 10, now);
    uint64_t t0 = now;
    st = command(&f, 0x88, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x90);
    CHECK(now - t0 >= 4 * REV);

    wd1770_write(&f, 1, 6, now);
    wd1770_write(&f, 2, 0, now);
    st = command(&f, 0x88, buf, NULL, &n, sizeof buf);
    CHECK((st & 0x10) != 0);

    wd1770_write(&f, 1, 5, now);
    wd1770_select(&f, 1, 0, 1, now);
    st = command(&f, 0x88, buf, NULL, &n, sizeof buf);
    CHECK((st & 0x10) != 0);
    wd1770_select(&f, 1, 0, 0, now);

    st = command(&f, 0xA8, NULL, buf, &n, 256);
    CHECK(st == 0xC0);
    CHECK(!f.drive[1].dirty);

    now += 10 * REV;
    wd1770_write(&f, 2, 1, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80);

    wd1770_write(&f, 0, 0x88, now);
    now += 5 * REV;
    wd1770_run(&f, now);
    CHECK((wd1770_read(&f, 0, now) & 0x04) != 0);
}

static void test_write_mfm_side1(void)
{
    static uint8_t img[ADL_SIZE];
    uint8_t out[256], in[256];
    size_t n = 0;
    wd1770_t f;
    int st;

    fill(img, 2, 16);
    wd1770_init(&f);
    wd1770_insert(&f, 0, img, sizeof img, 2, 16, 1, 1);
    wd1770_select(&f, 0, 1, 1, now);
    seek(&f, 39);
    for (int i = 0; i < 256; i++)
        out[i] = (uint8_t)(255 - i);

    wd1770_write(&f, 2, 15, now);
    st = command(&f, 0xA8, NULL, out, &n, 256);
    CHECK(st == 0x80);
    CHECK(n == 256);
    CHECK(f.drive[0].dirty);
    CHECK(memcmp(img + ((39 * 2 + 1) * 16 + 15) * 256, out, 256) == 0);
    CHECK(img[((39 * 2 + 1) * 16 + 14) * 256 + 255] ==
          pattern(1, 39, 14, 255));
    CHECK(img[((39 * 2) * 16 + 15) * 256] == pattern(0, 39, 15, 0));

    st = command(&f, 0x88, in, NULL, &n, 256);
    CHECK(st == 0x80 && memcmp(in, out, 256) == 0);

    wd1770_select(&f, 0, 0, 0, now);
    st = command(&f, 0x88, in, NULL, &n, 256);
    CHECK((st & 0x10) != 0);
}

/* A write sector whose bytes arrive 'gap' ticks after DRQ rises, with the
 * supply stopping after 'supply' bytes. Lost data appears once the gap reaches
 * the byte time (64 ticks MFM, 128 FM), and the command always ends with the
 * busy bit clear and INTRQ raised. Returns the final status. */
static int write_with_gap(int mfm, unsigned gap, size_t supply, size_t *sent)
{
    static uint8_t img[ADL_SIZE];
    wd1770_t f;
    uint64_t raised = 0;
    uint64_t limit;

    fill(img, mfm ? 2 : 1, mfm ? 16 : 10);
    wd1770_init(&f);
    wd1770_insert(&f, 0, img, sizeof img, mfm ? 2 : 1, mfm ? 16 : 10, mfm, 1);
    wd1770_select(&f, 0, 0, mfm, now);
    wd1770_write(&f, 2, 3, now);
    wd1770_write(&f, 0, 0xA0, now);
    *sent = 0;
    limit = now + 20 * REV;
    while (now < limit && !f.intrq)
    {
        now++;
        wd1770_run(&f, now);
        if (f.drq == 0)
        {
            raised = 0;
        }
        else if (raised == 0)
        {
            raised = now;
        }
        else if (now - raised >= gap && *sent < supply)
        {
            wd1770_write(&f, 3, (uint8_t)(*sent)++, now);
            raised = 0;
        }
    }
    CHECK(f.intrq != 0);
    CHECK((f.status & 0x01) == 0);
    return f.status;
}

static void test_write_lost_data_window(void)
{
    size_t n;

    CHECK((write_with_gap(1, 20, 256, &n) & 0x04) == 0 && n == 256);
    CHECK((write_with_gap(1, 63, 256, &n) & 0x04) == 0 && n == 256);
    CHECK((write_with_gap(1, 64, 256, &n) & 0x04) != 0);
    CHECK((write_with_gap(1, 200, 256, &n) & 0x04) != 0);
    CHECK((write_with_gap(0, 100, 256, &n) & 0x04) == 0 && n == 256);
    CHECK((write_with_gap(0, 127, 256, &n) & 0x04) == 0 && n == 256);
    CHECK((write_with_gap(0, 128, 256, &n) & 0x04) != 0);
}

/* Bytes that never come, first or last, end the command with lost data. */
static void test_write_missing_bytes(void)
{
    size_t n;

    CHECK((write_with_gap(1, 10, 0, &n) & 0x04) != 0 && n == 0);
    CHECK((write_with_gap(1, 10, 255, &n) & 0x04) != 0 && n == 255);
    CHECK((write_with_gap(0, 10, 0, &n) & 0x04) != 0 && n == 0);
    CHECK((write_with_gap(0, 10, 255, &n) & 0x04) != 0 && n == 255);
}

/* A protected disc shows write protect in the type I status. A seek that
 * starts with the track register out of step with the head (ADFS leaves 4
 * there after a restore) cannot find its target, and ends with seek error. */
static void test_protected_restore_then_seek(void)
{
    static uint8_t img[ADL_SIZE];
    wd1770_t f;
    int st;

    fill(img, 2, 16);
    wd1770_init(&f);
    wd1770_insert(&f, 0, img, sizeof img, 2, 16, 1, 0);
    wd1770_select(&f, 0, 0, 1, now);
    seek(&f, 11);
    st = command(&f, 0x04, NULL, NULL, NULL, 0);
    CHECK(st == (0x80 | 0x40 | 0x20 | 0x04));
    CHECK(f.drive[0].head == 0);
    wd1770_write(&f, 1, 4, now);
    wd1770_write(&f, 3, 11, now);
    st = command(&f, 0x14, NULL, NULL, NULL, 0);
    CHECK((st & 0x10) != 0 && (st & 0x40) != 0);
    CHECK(f.drive[0].head == 7);

    st = command(&f, 0xA0, NULL, NULL, NULL, 0);
    CHECK((st & 0x40) != 0 && (st & 0x01) == 0);
}

static void test_read_address(void)
{
    static uint8_t img[ADL_SIZE];
    uint8_t id[6];
    size_t n = 0;
    wd1770_t f;
    int st;

    wd1770_init(&f);
    wd1770_insert(&f, 0, img, sizeof img, 2, 16, 1, 1);
    wd1770_select(&f, 0, 0, 1, now);
    seek(&f, 12);
    st = command(&f, 0xC0, id, NULL, &n, sizeof id);
    CHECK(st == 0x80);
    CHECK(n == 6);
    CHECK(id[0] == 12 && id[1] == 0 && id[2] < 16 && id[3] == 1);
    CHECK(f.sector == 12);
    uint16_t crc = 0xFFFF;
    const uint8_t field[8] = {0xA1, 0xA1, 0xA1, 0xFE, id[0], id[1], id[2], 1};
    for (int i = 0; i < 8; i++)
    {
        crc ^= (uint16_t)(field[i] << 8);
        for (int b = 0; b < 8; b++)
            crc = (uint16_t)(crc & 0x8000u ? ((unsigned)crc << 1) ^ 0x1021u
                                             : (unsigned)crc << 1);
    }
    CHECK(id[4] == (crc >> 8) && id[5] == (crc & 0xFF));
}

static size_t put(uint8_t *s, size_t at, uint8_t v, int count)
{
    for (int i = 0; i < count; i++)
        s[at++] = v;
    return at;
}

static void test_format(void)
{
    static uint8_t img[DFS_SIZE];
    static uint8_t stream[3125];
    size_t at = 0;
    size_t n = 0;
    wd1770_t f;
    int st;

    fill(img, 1, 10);
    wd1770_init(&f);
    wd1770_insert(&f, 0, img, sizeof img, 1, 10, 0, 1);
    wd1770_select(&f, 0, 0, 0, now);
    seek(&f, 3);

    at = put(stream, at, 0xFF, 16);
    for (int r = 0; r < 10; r++)
    {
        at = put(stream, at, 0x00, 6);
        stream[at++] = 0xFE;
        stream[at++] = 3;
        stream[at++] = 0;
        stream[at++] = (uint8_t)((r * 3) % 10);
        stream[at++] = 1;
        stream[at++] = 0xF7;
        at = put(stream, at, 0xFF, 11);
        at = put(stream, at, 0x00, 6);
        stream[at++] = 0xFB;
        at = put(stream, at, (uint8_t)(0xE0 + r), 256);
        stream[at++] = 0xF7;
        at = put(stream, at, 0xFF, 16);
    }
    put(stream, at, 0xFF, (int)(sizeof stream - at));

    st = command(&f, 0xF0, NULL, stream, &n, sizeof stream);
    CHECK(st == 0x80);
    CHECK(!f.drq);
    CHECK(n >= 3000);
    CHECK(img[(3 * 10 + 0) * 256] == 0xE0);
    CHECK(img[(3 * 10 + 3) * 256 + 255] == 0xE1);
    CHECK(img[(3 * 10 + 7) * 256 + 128] == 0xE9);
    CHECK(img[(2 * 10 + 9) * 256 + 255] == pattern(0, 2, 9, 255));
    CHECK(img[(4 * 10) * 256] == pattern(0, 4, 0, 0));
}

/* A track of another shape on a sector image with no room to reshape ends the
 * command with a write fault and leaves the image and the cached track alone. */
static void test_format_no_room(void)
{
    static uint8_t img[DFS_SIZE];
    static uint8_t ref[DFS_SIZE];
    static uint8_t stream[3125];
    uint8_t in[256];
    size_t at = 0;
    size_t n = 0;
    wd1770_t f;
    int st;

    fill(img, 1, 10);
    memcpy(ref, img, sizeof img);
    wd1770_init(&f);
    wd1770_insert(&f, 0, img, sizeof img, 1, 10, 0, 1);
    wd1770_select(&f, 0, 0, 0, now);
    seek(&f, 3);
    at = put(stream, at, 0xFF, 16);
    for (int r = 0; r < 5; r++)
    {
        at = put(stream, at, 0x00, 6);
        stream[at++] = 0xFE;
        stream[at++] = 3;
        stream[at++] = 0;
        stream[at++] = (uint8_t)r;
        stream[at++] = 1;
        stream[at++] = 0xF7;
        at = put(stream, at, 0xFF, 11);
        at = put(stream, at, 0x00, 6);
        stream[at++] = 0xFB;
        at = put(stream, at, 0xE0, 256);
        stream[at++] = 0xF7;
        at = put(stream, at, 0xFF, 16);
    }
    put(stream, at, 0xFF, (int)(sizeof stream - at));
    st = command(&f, 0xF0, NULL, stream, &n, sizeof stream);
    CHECK((st & 0x20) != 0);
    CHECK(memcmp(img, ref, sizeof img) == 0);
    wd1770_write(&f, 2, 1, now);
    st = command(&f, 0x88, in, NULL, &n, 256);
    CHECK(st == 0x80 && in[0] == pattern(0, 3, 1, 0));
}

/* Deselecting the drive while Read Address waits must not complete it. */
/* An MFM Write Track stream of sectors of 512 bytes: ids 1 to 3, the second
 * with a deleted mark and the third with no CRC written after its data. */
static size_t mfm_stream(uint8_t *s)
{
    size_t at = put(s, 0, 0x4E, 24);

    for (int r = 1; r <= 3; r++)
    {
        at = put(s, at, 0x00, 12);
        at = put(s, at, 0xF5, 3);
        s[at++] = 0xFE;
        s[at++] = 6;
        s[at++] = 0;
        s[at++] = (uint8_t)r;
        s[at++] = 2;
        s[at++] = 0xF7;
        at = put(s, at, 0x4E, 22);
        at = put(s, at, 0x00, 12);
        at = put(s, at, 0xF5, 3);
        s[at++] = r == 2 ? 0xF8 : 0xFB;
        at = put(s, at, (uint8_t)(0x10 * r), 512);
        if (r == 3)
            at = put(s, at, 0x00, 2);
        else
            s[at++] = 0xF7;
        at = put(s, at, 0x4E, 24);
    }
    return at;
}

static void test_write_track_mfm(void)
{
    static mem_disc_t m;
    static uint8_t stream[6250];
    static uint8_t raw[6250];
    uint8_t buf[512];
    size_t n = 0;
    wd1770_t f;
    int st;

    mem_disc_init(&m, DISC_MFM, 6);
    mem_disc_ready(&m);
    wd1770_init(&f);
    wd1770_insert_image(&f, 0, &m.img, 1);
    wd1770_select(&f, 0, 0, 1, now);
    seek(&f, 6);

    size_t at = mfm_stream(stream);
    memset(stream + at, 0x4E, sizeof stream - at);
    st = command(&f, 0xF0, NULL, stream, &n, sizeof stream);
    CHECK(st == 0x80 && m.stores == 1);
    CHECK(m.track.nsec == 3);
    CHECK(m.track.sec[0].id_crc_ok && m.track.sec[0].data_crc_ok);
    CHECK(m.track.sec[0].n == 2 && m.track.sec[0].data_len == 512);
    CHECK(m.track.sec[1].deleted && m.track.sec[1].data_crc_ok);
    CHECK(!m.track.sec[2].data_crc_ok);
    CHECK(m.track.flags[m.track.sec[0].id_pos - 1] == DT_MARK);

    wd1770_write(&f, 2, 1, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80 && n == 512 && buf[0] == 0x10 && buf[511] == 0x10);
    wd1770_write(&f, 2, 3, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK((st & 0x7F) == 0x08 && buf[0] == 0x30);

    /* Read Track gives the bytes as they lie from the index. */
    st = command(&f, 0xE0, raw, NULL, &n, sizeof raw);
    CHECK(st == 0x80 && n == 6250);
    CHECK(memcmp(raw, m.track.bytes, 6250) == 0);
}

static void test_read_track_fm(void)
{
    static mem_disc_t m;
    static uint8_t raw[3125];
    size_t n = 0;
    wd1770_t f;

    mem_disc_odd(&m);
    wd1770_init(&f);
    wd1770_insert_image(&f, 0, &m.img, 1);
    wd1770_select(&f, 0, 0, 0, now);
    seek(&f, 5);
    CHECK(command(&f, 0xE0, raw, NULL, &n, sizeof raw) == 0x80);
    CHECK(n == 3125 && memcmp(raw, m.track.bytes, 3125) == 0);
    CHECK(raw[m.track.sec[1].dam_pos] == 0xF8);
}

/* The Plus 3's single density: both sides of a .dsd, a multi-sector write,
 * a format of side 1, and a 40-track .ssd. Sides interleave track by track. */
#define SSD40_SIZE (40 * 10 * 256)

static void test_fm_double_sided(void)
{
    static uint8_t img[DFS_SIZE * 2];
    static uint8_t stream[3125];
    uint8_t buf[2560], out[512];
    size_t at = 0, n = 0;
    wd1770_t f;
    int st;

    fill(img, 2, 10);
    wd1770_init(&f);
    CHECK(wd1770_insert_layout(&f, 0, img, sizeof img, 2, 0, 1) == 0);

    /* Side 1 reads its own sectors, side 0 the other's. */
    wd1770_select(&f, 0, 1, 0, now);
    seek(&f, 20);
    wd1770_write(&f, 2, 4, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80 && n == 256);
    CHECK(buf[0] == pattern(1, 20, 4, 0) && buf[255] == pattern(1, 20, 4, 255));
    wd1770_select(&f, 0, 0, 0, now);
    wd1770_write(&f, 2, 4, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80 && buf[0] == pattern(0, 20, 4, 0));

    /* A multi-sector write on side 1 lands on sectors 2 and 3 only. */
    for (int i = 0; i < 512; i++)
        out[i] = (uint8_t)(i * 5 + 1);
    wd1770_select(&f, 0, 1, 0, now);
    wd1770_write(&f, 2, 2, now);
    wd1770_write(&f, 0, 0xB0, now);
    for (size_t sent = 0; sent < 512;)
    {
        now += 16;
        wd1770_run(&f, now);
        if (f.drq)
            wd1770_write(&f, 3, out[sent++], now);
    }
    /* Let the second sector reach the disc, then stop the command. */
    for (int i = 0; i < 4000 && !f.drq; i++)
    {
        now += 16;
        wd1770_run(&f, now);
    }
    wd1770_write(&f, 0, 0xD0, now);
    CHECK(memcmp(img + ((20 * 2 + 1) * 10 + 2) * 256, out, 512) == 0);
    CHECK(img[((20 * 2 + 1) * 10 + 1) * 256 + 255] == pattern(1, 20, 1, 255));
    CHECK(img[((20 * 2) * 10 + 2) * 256] == pattern(0, 20, 2, 0));

    /* Format side 1 of track 6. */
    seek(&f, 6);
    at = put(stream, at, 0xFF, 16);
    for (int r = 0; r < 10; r++)
    {
        at = put(stream, at, 0x00, 6);
        stream[at++] = 0xFE;
        stream[at++] = 6;
        stream[at++] = 0; /* DFS numbers both sides 0 in the ID */
        stream[at++] = (uint8_t)r;
        stream[at++] = 1;
        stream[at++] = 0xF7;
        at = put(stream, at, 0xFF, 11);
        at = put(stream, at, 0x00, 6);
        stream[at++] = 0xFB;
        at = put(stream, at, (uint8_t)(0xA0 + r), 256);
        stream[at++] = 0xF7;
        at = put(stream, at, 0xFF, 16);
    }
    put(stream, at, 0xFF, (int)(sizeof stream - at));
    st = command(&f, 0xF0, NULL, stream, &n, sizeof stream);
    CHECK(st == 0x80);
    CHECK(img[((6 * 2 + 1) * 10 + 5) * 256 + 9] == 0xA5);
    CHECK(img[((6 * 2) * 10 + 5) * 256] == pattern(0, 6, 5, 0));
    wd1770_write(&f, 2, 8, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80 && buf[0] == 0xA8);
}

static void test_fm_40_track(void)
{
    static uint8_t img[SSD40_SIZE];
    uint8_t buf[256], out[256];
    size_t n = 0;
    wd1770_t f;
    int st;

    for (int t = 0; t < 40; t++)
        for (int r = 0; r < 10; r++)
            for (int i = 0; i < 256; i++)
                img[(t * 10 + r) * 256 + i] = pattern(0, t, r, i);
    wd1770_init(&f);
    CHECK(wd1770_insert_layout(&f, 0, img, sizeof img, 1, 0, 1) == 0);
    wd1770_select(&f, 0, 0, 0, now);

    seek(&f, 39);
    wd1770_write(&f, 2, 9, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80 && buf[255] == pattern(0, 39, 9, 255));

    for (int i = 0; i < 256; i++)
        out[i] = (uint8_t)(i ^ 0x5A);
    st = command(&f, 0xA0, NULL, out, &n, 256);
    CHECK(st == 0x80);
    CHECK(memcmp(img + (39 * 10 + 9) * 256, out, 256) == 0);
    CHECK(img[(39 * 10 + 8) * 256 + 255] == pattern(0, 39, 8, 255));
    CHECK(f.drive[0].dirty);
}

static void test_status_bits(void)
{
    static uint8_t img[DFS_SIZE];
    static uint8_t stream[3125];
    uint8_t buf[256] = {0};
    size_t n = 0;
    wd1770_t f;
    int st;

    fill(img, 1, 10);
    wd1770_init(&f);
    wd1770_insert(&f, 0, img, sizeof img, 1, 10, 0, 0);
    wd1770_select(&f, 0, 0, 0, now);

    /* A read-only disc shows write protect after a type I command, and
     * stops writes and Write Track before they start. */
    st = command(&f, 0x08, NULL, NULL, NULL, 0);
    CHECK((st & 0xE5) == 0xE4);
    seek(&f, 2);
    wd1770_write(&f, 2, 1, now);
    st = command(&f, 0xA0, NULL, buf, &n, sizeof buf);
    CHECK((st & 0x7F) == 0x40 && n == 0);
    st = command(&f, 0xF0, NULL, stream, &n, sizeof stream);
    CHECK((st & 0x7F) == 0x40 && n == 0);

    /* With the head loaded flag the spin-up wait is skipped once the motor
     * runs. */
    uint64_t t0 = now;
    st = command(&f, 0x08, NULL, NULL, NULL, 0);
    CHECK(now - t0 < 2 * REV);

    /* A read nobody services loses data on every byte after the first. */
    wd1770_write(&f, 2, 1, now);
    wd1770_write(&f, 0, 0x80, now);
    now += 3 * REV;
    wd1770_run(&f, now);
    CHECK((wd1770_peek(&f, 0) & 0x04) != 0);
    CHECK(f.intrq);

    /* A sector that is not on the track ends in record not found after five
     * turns of the disc. */
    (void)wd1770_read(&f, 0, now);
    wd1770_write(&f, 2, 40, now);
    t0 = now;
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK((st & 0x7F) == 0x10 && n == 0);
    CHECK(now - t0 >= 4 * REV);

    /* The motor stops after ten idle index pulses. */
    now += 12 * REV;
    CHECK((wd1770_read(&f, 0, now) & 0x80) == 0);
}

static void test_deselect_mid_search(void)
{
    static uint8_t img[DFS_SIZE];
    wd1770_t f;

    wd1770_init(&f);
    wd1770_insert(&f, 0, img, sizeof img, 1, 10, 0, 1);
    wd1770_select(&f, 0, 0, 0, now);
    seek(&f, 2);
    wd1770_write(&f, 0, 0xC0, now);
    wd1770_select(&f, -1, 0, 0, now);
    CHECK(transfer(&f, NULL, NULL, NULL, 0, 10) == -1);
    wd1770_select(&f, 0, 0, 0, now);
    CHECK((transfer(&f, NULL, NULL, NULL, 0, 10) & 0x11) == 0);
}

static void test_no_disc(void)
{
    wd1770_t f;

    wd1770_init(&f);
    wd1770_select(&f, 0, 0, 0, now);
    wd1770_write(&f, 0, 0x00, now);
    CHECK(transfer(&f, NULL, NULL, NULL, 0, 20) == -1);
    CHECK((wd1770_read(&f, 0, now) & 0x81) == 0x81);
    wd1770_write(&f, 0, 0xD8, now);
    CHECK(f.intrq);
    CHECK((wd1770_read(&f, 0, now) & 0x01) == 0);
    CHECK(!f.intrq);
}

static void test_insert_layout_and_dirty(void)
{
    static uint8_t img[ADL_SIZE];
    wd1770_t f;

    fill(img, 2, 16);
    wd1770_init(&f);
    CHECK(wd1770_insert_layout(&f, 0, img, sizeof img, 2, 1, 1) == 0);
    wd1770_select(&f, 0, 1, 1, now);
    seek(&f, 39);
    CHECK(!wd1770_take_dirty(&f, 0));
    f.drive[0].dirty = 1;
    CHECK(wd1770_take_dirty(&f, 0));
    CHECK(!wd1770_take_dirty(&f, 0));
    CHECK(!wd1770_take_dirty(&f, -1));
    CHECK(!wd1770_take_dirty(&f, WD1770_DRIVES));
    CHECK(wd1770_insert_layout(&f, 1, img, sizeof img, 1, 0, 0) == 0);
}

static void test_weak_byte(void)
{
    static mem_disc_t m;
    static uint8_t data[256];
    uint8_t a[256];
    uint8_t b[256];
    size_t n = 0;
    wd1770_t f;

    mem_disc_init(&m, DISC_FM, 3);
    disc_track_add_sector(&m.track, 3, 0, 1, 1, DISC_DAM, data, 256, 0);
    mem_disc_ready(&m);
    m.track.flags[m.track.sec[0].dam_pos + 1u + 10u] |= DT_WEAK;
    wd1770_init(&f);
    CHECK(wd1770_insert_image(&f, 0, &m.img, 1) == 0);
    wd1770_select(&f, 0, 0, 0, now);
    seek(&f, 3);

    /* A weak byte reads differently each time, and its neighbours do not. */
    wd1770_write(&f, 2, 1, now);
    CHECK((command(&f, 0x80, a, NULL, &n, sizeof a) & 0x7F) == 0 && n == 256);
    CHECK((command(&f, 0x80, b, NULL, &n, sizeof b) & 0x7F) == 0 && n == 256);
    CHECK(a[10] != b[10] && a[9] == b[9] && a[11] == b[11]);
}

static void test_protected_track(void)
{
    static mem_disc_t m;
    uint8_t buf[256];
    size_t n = 0;
    wd1770_t f;
    int st;

    mem_disc_odd(&m);
    wd1770_init(&f);
    CHECK(wd1770_insert_image(&f, 0, &m.img, 1) == 0);
    wd1770_select(&f, 0, 0, 0, now);
    seek(&f, 5);

    wd1770_write(&f, 2, 2, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK((st & 0x7F) == 0x20 && n == 256 && buf[0] == 0xA5);

    wd1770_write(&f, 2, 3, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK((st & 0x7F) == 0x08 && n == 256);

    wd1770_write(&f, 2, 4, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK((st & 0x7F) == 0x18 && n == 0);

    wd1770_write(&f, 2, 1, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK((st & 0x7F) == 0 && n == 256 && (buf[0] == 0xA5 || buf[0] == 0x5A));

    /* Read Address walks the headers as they pass, the bad one included. */
    int seen[5] = {0};
    int bad = 0;

    for (int i = 0; i < 12; i++)
    {
        uint8_t id[6];

        st = command(&f, 0xC0, id, NULL, &n, sizeof id);
        CHECK(n == 6 && id[0] == 5 && id[2] >= 1 && id[2] <= 4);
        seen[id[2]]++;
        bad += (st & 0x08) != 0;
        CHECK(((st & 0x08) != 0) == (id[2] == 4));
    }
    CHECK(seen[1] > 0 && seen[2] > 0 && seen[3] > 0 && seen[4] > 0 && bad > 0);

    /* A multi-sector read stops at the deleted sector. */
    wd1770_write(&f, 2, 1, now);
    st = command(&f, 0x90, NULL, NULL, &n, 0);
    CHECK((st & 0x20) != 0 && f.sector == 2);
}

/* A changed disc is not turning for the change window, the track read from
 * the old one is dropped, and a command running on it ends without writing
 * anything to the new one. */
static void test_media_change(void)
{
    static uint8_t a[DFS_SIZE], b[DFS_SIZE];
    uint8_t buf[256];
    size_t n = 0;
    wd1770_t f;
    int st;

    fill(a, 1, 10);
    fill(b, 1, 10);
    b[5 * 10 * 256 + 256] ^= 0xFF;
    wd1770_init(&f);
    wd1770_insert(&f, 0, a, sizeof a, 1, 10, 0, 1);
    wd1770_select(&f, 0, 0, 0, now);
    seek(&f, 5);
    wd1770_write(&f, 2, 1, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80 && buf[0] == a[5 * 10 * 256 + 256]);
    CHECK(f.trk_valid);

    /* Swapped with no gap: the old track is gone, and nothing turns until
     * the window has passed. */
    wd1770_eject(&f, 0);
    CHECK(!f.trk_valid);
    wd1770_insert(&f, 0, b, sizeof b, 1, 10, 0, 1);
    wd1770_write(&f, 2, 1, now);
    wd1770_write(&f, 0, 0x80, now);
    CHECK(transfer(&f, buf, NULL, &n, sizeof buf, 2) == -1);
    st = transfer(&f, buf, NULL, &n, sizeof buf, 20);
    CHECK(st == 0x80 && buf[0] == b[5 * 10 * 256 + 256]);

    /* A write on its way when the disc goes is dropped, not stored on the
     * next disc. */
    wd1770_write(&f, 2, 1, now);
    wd1770_write(&f, 0, 0xA8, now);
    for (int i = 0; i < 100000 && !f.drq; i++)
    {
        now += 16;
        wd1770_run(&f, now);
    }
    CHECK(f.drq);
    wd1770_write(&f, 3, 0x55, now);
    wd1770_eject(&f, 0);
    CHECK(!f.drq && (f.status & 0x01) == 0 && (f.status & 0x10) != 0);
    CHECK(!wd1770_take_dirty(&f, 0));
    wd1770_insert(&f, 0, a, sizeof a, 1, 10, 0, 1);
    now += DISC_CHANGE_TIME;
    wd1770_run(&f, now);
    CHECK(!wd1770_take_dirty(&f, 0));
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80 && buf[0] == a[5 * 10 * 256 + 256]);
}

/* A change on drive 1 leaves drive 0's track and spin alone, a reset keeps a
 * change window, a restarted clock drops it, and a Type I command cut short
 * reports no error. */
static void test_media_change_more(void)
{
    static uint8_t a[DFS_SIZE], b[DFS_SIZE], c[DFS_SIZE];
    uint8_t buf[256];
    size_t n = 0;
    wd1770_t f;
    int st;

    fill(a, 1, 10);
    fill(b, 1, 10);
    fill(c, 1, 10);
    b[5 * 10 * 256 + 256] ^= 0xFF;
    b[256] ^= 0xFF;
    wd1770_init(&f);
    wd1770_insert(&f, 0, a, sizeof a, 1, 10, 0, 1);
    wd1770_insert(&f, 1, c, sizeof c, 1, 10, 0, 1);
    wd1770_select(&f, 0, 0, 0, now);
    seek(&f, 5);
    wd1770_write(&f, 2, 1, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80 && f.trk_valid && f.trk_unit == 0);

    wd1770_eject(&f, 1);
    wd1770_insert(&f, 1, b, sizeof b, 1, 10, 0, 1);
    CHECK(f.trk_valid && f.trk_unit == 0);
    wd1770_write(&f, 2, 1, now);
    st = command(&f, 0x80, buf, NULL, &n, sizeof buf);
    CHECK(st == 0x80 && buf[0] == a[5 * 10 * 256 + 256]);

    /* Drive 1 is held for the window, then reads its new disc. */
    wd1770_select(&f, 1, 0, 0, now);
    wd1770_write(&f, 1, 0, now);
    wd1770_write(&f, 2, 1, now);
    wd1770_write(&f, 0, 0x80, now);
    CHECK(transfer(&f, buf, NULL, &n, sizeof buf, 2) == -1);
    st = transfer(&f, buf, NULL, &n, sizeof buf, 20);
    CHECK(st == 0x80 && buf[0] == b[256] && b[256] != c[256]);

    /* A reset keeps the window. */
    wd1770_select(&f, 0, 0, 0, now);
    wd1770_eject(&f, 0);
    wd1770_insert(&f, 0, a, sizeof a, 1, 10, 0, 1);
    wd1770_reset(&f);
    CHECK(f.ready_at[0] > f.last_now);

    /* A restarted clock drops it. */
    wd1770_clock_reset(&f);
    CHECK(f.ready_at[0] == 0u && f.last_now == 0u);

    /* A seek cut short ends without an error flag. */
    now = 0;
    wd1770_write(&f, 3, 40, now);
    wd1770_write(&f, 0, 0x10, now);
    now += 1000;
    wd1770_run(&f, now);
    CHECK((f.status & 0x01) != 0);
    wd1770_eject(&f, 0);
    CHECK((f.status & 0x01) == 0 && (f.status & 0x10) == 0);
}

int main(void)
{
    test_spinup_and_seek();
    test_read();
    test_write_mfm_side1();
    test_write_lost_data_window();
    test_write_missing_bytes();
    test_protected_restore_then_seek();
    test_read_address();
    test_format();
    test_format_no_room();
    test_deselect_mid_search();
    test_no_disc();
    test_insert_layout_and_dirty();
    test_protected_track();
    test_write_track_mfm();
    test_read_track_fm();
    test_fm_double_sided();
    test_fm_40_track();
    test_status_bits();
    test_weak_byte();
    test_media_change();
    test_media_change_more();
    if (failures != 0)
    {
        printf("wd1770: %d failures\n", failures);
        return 1;
    }
    printf("wd1770: all tests passed\n");
    return 0;
}
