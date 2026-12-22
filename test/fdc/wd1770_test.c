#include "wd1770.h"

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

    uint64_t t0 = now;
    st = command(&f, 0x00, NULL, NULL, NULL, 0);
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

int main(void)
{
    test_spinup_and_seek();
    test_read();
    test_write_mfm_side1();
    test_no_disc();
    if (failures != 0)
    {
        printf("wd1770: %d failures\n", failures);
        return 1;
    }
    printf("wd1770: all tests passed\n");
    return 0;
}
