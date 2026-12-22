#include "wd1770.h"

#include <stdio.h>
#include <string.h>

#define TRACKS 80
#define REV 400000u
#define DFS_SIZE (TRACKS * 10 * 256)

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
    test_no_disc();
    if (failures != 0)
    {
        printf("wd1770: %d failures\n", failures);
        return 1;
    }
    printf("wd1770: all tests passed\n");
    return 0;
}
