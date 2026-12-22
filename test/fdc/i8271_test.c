#include "i8271.h"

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

int main(void)
{
    test_seek_and_status();
    if (failures == 0)
        printf("i8271: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
