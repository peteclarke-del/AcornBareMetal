#include "inflate.h"
#include "tape_src.h"

#include <stdio.h>
#include <stdlib.h>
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

/* Header lines are skipped; times must increase. */
static void test_capture(void)
{
    static const char text[] = "BBC-CASSETTE-CAPTURE 1\n"
                               "100 1\n300 0\n300 1\n900 1\n";
    uint64_t edge = 0;
    tape_src_t *s = tape_src_open((const uint8_t *)text, sizeof(text) - 1,
                                  NULL, 0);

    CHECK(s != NULL);
    CHECK(tape_src_length(s) == 900);
    CHECK(tape_src_position(s) == 0);
    CHECK(tape_src_peek(s, &edge) && edge == 100);
    CHECK(tape_src_peek(s, &edge) && edge == 100);
    tape_src_advance(s);
    CHECK(tape_src_position(s) == 100);
    CHECK(tape_src_peek(s, &edge) && edge == 300);
    tape_src_advance(s);
    CHECK(tape_src_peek(s, &edge) && edge == 900);
    tape_src_advance(s);
    CHECK(tape_src_peek(s, &edge) == 0);
    tape_src_advance(s);
    CHECK(tape_src_position(s) == 900);
    tape_src_rewind(s);
    CHECK(tape_src_position(s) == 0);
    CHECK(tape_src_peek(s, &edge) && edge == 100);
    tape_src_close(s);
}

static void test_empty(void)
{
    uint64_t edge;
    tape_src_t *s = tape_src_open((const uint8_t *)"x\n", 2, NULL, 0);

    CHECK(s != NULL);
    CHECK(tape_src_peek(s, &edge) == 0);
    CHECK(tape_src_length(s) == 0);
    tape_src_close(s);
    CHECK(tape_src_peek(NULL, &edge) == 0);
    tape_src_close(NULL);
}

/* ---- UEF ---- */

typedef struct
{
    uint8_t b[4096];
    size_t n;
} buf_t;

static void put(buf_t *x, const void *p, size_t n)
{
    memcpy(x->b + x->n, p, n);
    x->n += n;
}

static void uef_start(buf_t *x)
{
    static const uint8_t head[12] = {'U', 'E', 'F', ' ', 'F', 'i',
                                     'l', 'e', '!', 0,   10,  0};

    x->n = 0;
    put(x, head, sizeof(head));
}

static void chunk(buf_t *x, unsigned id, const void *body, size_t len)
{
    uint8_t h[6] = {(uint8_t)id, (uint8_t)(id >> 8), (uint8_t)len,
                    (uint8_t)(len >> 8), 0, 0};

    put(x, h, sizeof(h));
    put(x, body, len);
}

static size_t edge_count(tape_src_t *s, uint64_t *last)
{
    uint64_t e;
    size_t n = 0;

    *last = 0;
    while (tape_src_peek(s, &e))
    {
        tape_src_advance(s);
        *last = e;
        n++;
    }
    return n;
}

static tape_src_t *open_buf(const buf_t *x)
{
    return tape_src_open(x->b, x->n, NULL, 0);
}

/* Counts and end times: Q quarter cycles of 1200 Hz last Q*10000/3 ticks. */
static void check_run(const buf_t *x, size_t edges, uint64_t last, int line)
{
    uint64_t l;
    tape_src_t *s = open_buf(x);
    size_t n;

    if (s == NULL)
    {
        printf("FAIL line %d: open\n", line);
        failures++;
        return;
    }
    n = edge_count(s, &l);
    if (n != edges || l != last)
    {
        printf("FAIL line %d: %zu edges ending %llu, want %zu ending %llu\n",
               line, n, (unsigned long long)l, edges,
               (unsigned long long)last);
        failures++;
    }
    CHECK(tape_src_length(s) == last);
    tape_src_close(s);
}

#define RUN(x, e, t) check_run((x), (e), (t), __LINE__)

static void test_frames(void)
{
    buf_t x;
    uint8_t ff = 0xFF;
    uint8_t zero = 0;
    uint8_t baud300[2] = {0x2C, 0x01};
    tape_src_t *s;
    uint64_t e;

    uef_start(&x);
    chunk(&x, 0x0100, &ff, 1);
    RUN(&x, 38, 133333);

    /* The first edge is the end of the first low half cycle. */
    s = open_buf(&x);
    CHECK(s != NULL && tape_src_peek(s, &e) && e == 6666);
    tape_src_close(s);

    uef_start(&x);
    chunk(&x, 0x0117, baud300, 2);
    chunk(&x, 0x0100, &zero, 1);
    /* 300 baud: 10 bits, 4 times as long; nine zeros and a one. */
    RUN(&x, 9 * 8 + 16, 533333);
}

static void test_carrier_and_gaps(void)
{
    buf_t x;
    uint8_t cycles[2] = {100, 0};
    uint8_t one[2] = {1, 0};
    uint8_t gap[2] = {0x60, 0x09}; /* 2400 */
    uint8_t fgap[4] = {0, 0, 0, 0x3F}; /* 0.5 */
    uint8_t both[4] = {10, 0, 10, 0};
    uint8_t hz[4] = {0, 0, 0x16, 0x45}; /* 2400.0 */
    tape_src_t *s;
    uint64_t e;

    uef_start(&x);
    chunk(&x, 0x0110, cycles, 2);
    RUN(&x, 200, 666666);

    uef_start(&x);
    chunk(&x, 0x0112, gap, 2);
    chunk(&x, 0x0110, one, 2);
    s = open_buf(&x);
    CHECK(s != NULL && tape_src_peek(s, &e) && e == 16000000u + 3333u);
    tape_src_close(s);

    uef_start(&x);
    chunk(&x, 0x0116, fgap, 4);
    chunk(&x, 0x0110, one, 2);
    RUN(&x, 2, 8000000u + 6666u);

    /* Tone, a &AA dummy byte, tone. */
    uef_start(&x);
    chunk(&x, 0x0111, both, 4);
    RUN(&x, 70, 266666);

    /* A base frequency of 2400 Hz halves every time. */
    uef_start(&x);
    chunk(&x, 0x0113, hz, 4);
    chunk(&x, 0x0110, cycles, 2);
    RUN(&x, 200, 333333);
}

static void test_formats(void)
{
    buf_t x;
    uint8_t d7e[4] = {7, 'E', 1, 3};
    uint8_t d7o[4] = {7, 'O', 1, 3};
    uint8_t neg[4] = {8, 'N', 0xFF, 0};
    uint8_t bad[4] = {9, 'N', 1, 0};
    uint8_t expl[2] = {0x04, 0xFF};

    uef_start(&x);
    chunk(&x, 0x0104, d7e, 4);
    RUN(&x, 26, 133333);
    uef_start(&x);
    chunk(&x, 0x0104, d7o, 4);
    RUN(&x, 28, 133333);
    uef_start(&x);
    chunk(&x, 0x0104, neg, 4);
    RUN(&x, 24, 140000);
    uef_start(&x);
    chunk(&x, 0x0104, bad, 4);
    RUN(&x, 0, 0);
    uef_start(&x);
    chunk(&x, 0x0102, expl, 2);
    RUN(&x, 34, 160000);
}

static void test_security(void)
{
    buf_t x;
    /* Three cycles, slow fast slow, plain waves. */
    uint8_t waves[6] = {3, 0, 0, 'W', 'W', 0x40};
    uint8_t first[6] = {3, 0, 0, 'P', 'W', 0x40};
    uint8_t last[6] = {3, 0, 0, 'W', 'P', 0x40};
    uint8_t cut[6] = {200, 0, 0, 'W', 'W', 0x40};

    uef_start(&x);
    chunk(&x, 0x0114, waves, 6);
    RUN(&x, 6, 33333);
    uef_start(&x);
    chunk(&x, 0x0114, first, 6);
    RUN(&x, 5, 26666);
    uef_start(&x);
    chunk(&x, 0x0114, last, 6);
    RUN(&x, 5, 26666);
    uef_start(&x);
    chunk(&x, 0x0114, cut, 6);
    RUN(&x, 0, 0);
}

static void test_unknown_and_damage(void)
{
    buf_t x;
    uint8_t ff = 0xFF;
    uint8_t text[4] = {'h', 'i', 0, 0};
    uint8_t cut[8] = {0};
    tape_src_t *s;
    unsigned id = 0;

    uef_start(&x);
    chunk(&x, 0x0000, text, 3);
    chunk(&x, 0x0115, text, 2);
    chunk(&x, 0x0115, text, 2);
    chunk(&x, 0x0100, &ff, 1);
    chunk(&x, 0x0100, &ff, 0);
    RUN(&x, 38, 133333);
    s = open_buf(&x);
    CHECK(tape_src_note(s, 0, &id) && id == 0x0115);
    CHECK(tape_src_note(s, 1, &id) == 0);
    tape_src_close(s);

    /* A last chunk that claims more than is left is dropped. */
    uef_start(&x);
    chunk(&x, 0x0100, &ff, 1);
    chunk(&x, 0x0100, cut, 8);
    x.n -= 3;
    RUN(&x, 38, 133333);

    /* Header only, short header, wrong signature. */
    uef_start(&x);
    RUN(&x, 0, 0);
    s = tape_src_open(x.b, 5, NULL, 0); /* too short: read as a capture */
    CHECK(s != NULL);
    tape_src_close(s);
}

/* A UEF in a gzip file with one stored block. */
static void test_gzip(void)
{
    buf_t x;
    uint8_t ff = 0xFF;
    uint8_t gz[256];
    size_t n = 0;
    uint32_t crc;
    uint8_t head[10] = {0x1F, 0x8B, 8, 0, 0, 0, 0, 0, 0, 0xFF};
    tape_src_t *s;
    uint64_t last;
    char err[64];

    uef_start(&x);
    chunk(&x, 0x0100, &ff, 1);
    memcpy(gz, head, sizeof(head));
    n = sizeof(head);
    gz[n++] = 1;
    gz[n++] = (uint8_t)x.n;
    gz[n++] = 0;
    gz[n++] = (uint8_t)~x.n;
    gz[n++] = 0xFF;
    memcpy(gz + n, x.b, x.n);
    n += x.n;
    crc = inflate_crc32(0, x.b, x.n);
    for (int i = 0; i < 4; i++)
    {
        gz[n++] = (uint8_t)(crc >> (8 * i));
    }
    gz[n++] = (uint8_t)x.n;
    gz[n++] = 0;
    gz[n++] = 0;
    gz[n++] = 0;
    s = tape_src_open(gz, n, err, sizeof(err));
    CHECK(s != NULL);
    CHECK(edge_count(s, &last) == 38 && last == 133333);
    tape_src_close(s);
    gz[n - 9] ^= 1;
    CHECK(tape_src_open(gz, n, err, sizeof(err)) == NULL);
    CHECK(err[0] != '\0');
}

static void test_rewind_and_blocks(void)
{
    buf_t x;
    uint8_t ff = 0xFF;
    uint8_t one[2] = {1, 0};
    tape_src_t *s;
    uint64_t last;
    unsigned total;

    uef_start(&x);
    chunk(&x, 0x0110, one, 2);
    chunk(&x, 0x0100, &ff, 1);
    chunk(&x, 0x0100, &ff, 1);
    s = open_buf(&x);
    CHECK(tape_src_block(s, &total) == 0 && total == 2);
    CHECK(edge_count(s, &last) == 78);
    CHECK(tape_src_block(s, &total) == 2);
    CHECK(tape_src_position(s) == last);
    tape_src_rewind(s);
    CHECK(tape_src_position(s) == 0 && tape_src_block(s, NULL) == 0);
    CHECK(edge_count(s, &last) == 78);
    tape_src_close(s);
}

/* Every data chunk kind counts as a block. */
static void test_block_kinds(void)
{
    buf_t x;
    uint8_t ff = 0xFF;
    uint8_t d8n1[4] = {8, 'N', 1, 0x55};
    uint8_t expl[2] = {0x04, 0xFF};
    tape_src_t *s;
    unsigned total;

    uef_start(&x);
    chunk(&x, 0x0100, &ff, 1);
    chunk(&x, 0x0104, d8n1, 4);
    chunk(&x, 0x0102, expl, 2);
    s = open_buf(&x);
    CHECK(s != NULL && tape_src_block(s, &total) == 0 && total == 3);
    tape_src_close(s);
}

/* The base frequency is taken from 600 to 2400 Hz inclusive; outside that the
 * chunk is skipped and noted. */
static void test_baud_range(void)
{
    static const uint8_t hz[4][4] = {{0x00, 0xC0, 0x15, 0x44},
                                     {0x00, 0x00, 0x16, 0x44},
                                     {0x00, 0x00, 0x16, 0x45},
                                     {0x00, 0x10, 0x16, 0x45}};
    static const int taken[4] = {0, 1, 1, 0};

    for (int i = 0; i < 4; i++)
    {
        buf_t x;
        tape_src_t *s;
        unsigned id = 0;

        uef_start(&x);
        chunk(&x, 0x0113, hz[i], 4);
        s = open_buf(&x);
        CHECK(s != NULL);
        CHECK((tape_src_note(s, 0, &id) == 0) == (taken[i] != 0));
        if (!taken[i])
        {
            CHECK(id == 0x0113u);
        }
        tape_src_close(s);
    }
}

/* Cut a UEF at every length and change every byte: no crash, no hang. */
static void test_fuzz(void)
{
    buf_t x;
    uint8_t body[] = {'A', 'B', 'C'};
    uint8_t cycles[2] = {3, 0};
    uint8_t d7e[4] = {7, 'E', 1, 3};
    uint8_t expl[2] = {0x04, 0xFF};
    uint8_t gap[2] = {5, 0};
    uint8_t both[4] = {2, 0, 2, 0};
    uint8_t fgap[4] = {0, 0, 0x80, 0x3F};
    uint8_t hz[4] = {0, 0, 0x96, 0x44};
    uint8_t baud[2] = {0x2C, 0x01};
    uint8_t sec[6] = {9, 0, 0, 'P', 'P', 0x55};
    uef_start(&x);
    chunk(&x, 0x0110, cycles, 2);
    chunk(&x, 0x0100, body, 3);
    chunk(&x, 0x0104, d7e, 4);
    chunk(&x, 0x0102, expl, 2);
    chunk(&x, 0x0112, gap, 2);
    chunk(&x, 0x0111, both, 4);
    chunk(&x, 0x0116, fgap, 4);
    chunk(&x, 0x0113, hz, 4);
    chunk(&x, 0x0117, baud, 2);
    chunk(&x, 0x0114, sec, 6);
    chunk(&x, 0x0100, body, 3);
    for (size_t n = 0; n < 5; n++)
    {
        chunk(&x, 0x0114, sec, n);
    }
    for (size_t cut = 0; cut <= x.n; cut++)
    {
        /* An exact-size copy, so a read past the end trips the sanitizer. */
        uint8_t *copy = (uint8_t *)malloc(cut != 0 ? cut : 1u);
        tape_src_t *s;
        uint64_t last;

        CHECK(copy != NULL);
        memcpy(copy, x.b, cut);
        s = tape_src_open(copy, cut, NULL, 0);
        if (s != NULL)
        {
            (void)edge_count(s, &last);
            tape_src_close(s);
        }
        free(copy);
    }
    for (size_t i = 0; i < x.n; i++)
    {
        for (unsigned v = 0; v < 256; v += 51)
        {
            uint8_t *copy = (uint8_t *)malloc(x.n);
            tape_src_t *s;
            uint64_t last;

            CHECK(copy != NULL);
            memcpy(copy, x.b, x.n);
            copy[i] = (uint8_t)v;
            s = tape_src_open(copy, x.n, NULL, 0);
            if (s != NULL)
            {
                (void)edge_count(s, &last);
                tape_src_close(s);
            }
            free(copy);
        }
    }
}

/* ---- CSW ---- */

static void csw_header(buf_t *x, int version, unsigned rate, unsigned comp,
                       unsigned ext)
{
    uint8_t h[0x34];

    memset(h, 0, sizeof(h));
    memcpy(h, "Compressed Square Wave", 22);
    h[22] = 0x1A;
    h[23] = (uint8_t)version;
    x->n = 0;
    if (version == 1)
    {
        h[25] = (uint8_t)rate;
        h[26] = (uint8_t)(rate >> 8);
        h[27] = (uint8_t)comp;
        put(x, h, 0x20);
    }
    else
    {
        for (int i = 0; i < 4; i++)
        {
            h[25 + i] = (uint8_t)(rate >> (8 * i));
        }
        h[33] = (uint8_t)comp;
        h[35] = (uint8_t)ext;
        put(x, h, 0x34);
        for (unsigned i = 0; i < ext; i++)
        {
            x->b[x->n++] = 0xEE;
        }
    }
}

static void test_csw(void)
{
    buf_t x;
    const uint8_t pulses[] = {1, 2, 0, 0x2C, 0x01, 0, 0, 3};
    uint8_t z[2 + 5 + sizeof(pulses) + 4] = {0x78, 0x01, 1};
    tape_src_t *s;
    uint64_t e;
    uint64_t last;
    char err[64] = "";

    /* 8000 samples a second: 2000 ticks a sample. */
    csw_header(&x, 1, 8000, 1, 0);
    put(&x, pulses, sizeof(pulses));
    s = open_buf(&x);
    CHECK(s != NULL);
    CHECK(tape_src_peek(s, &e) && e == 2000);
    CHECK(edge_count(s, &last) == 4 && last == 612000);
    CHECK(tape_src_length(s) == 612000);
    tape_src_rewind(s);
    CHECK(tape_src_peek(s, &e) && e == 2000);
    tape_src_close(s);

    /* Version 2 with header extension and a zlib stored block. */
    z[2] = 1;
    z[3] = sizeof(pulses);
    z[4] = 0;
    z[5] = (uint8_t)~sizeof(pulses);
    z[6] = 0xFF;
    memcpy(z + 7, pulses, sizeof(pulses));
    csw_header(&x, 2, 8000, 2, 7);
    put(&x, z, sizeof(z));
    s = open_buf(&x);
    CHECK(s != NULL && edge_count(s, &last) == 4 && last == 612000);
    tape_src_close(s);

    /* A run length escape cut short ends the tape. */
    csw_header(&x, 1, 8000, 1, 0);
    put(&x, pulses, 4);
    s = open_buf(&x);
    CHECK(s != NULL && edge_count(s, &last) == 2);
    tape_src_close(s);

    csw_header(&x, 1, 0, 1, 0);
    CHECK(tape_src_open(x.b, x.n, err, sizeof(err)) == NULL && err[0] != 0);
    csw_header(&x, 1, 8000, 3, 0);
    CHECK(tape_src_open(x.b, x.n, err, sizeof(err)) == NULL);
    csw_header(&x, 2, 8000, 1, 200);
    x.n = 0x34 + 100;
    CHECK(tape_src_open(x.b, x.n, err, sizeof(err)) == NULL);
    csw_header(&x, 2, 8000, 2, 0);
    put(&x, "\x78\x00", 2);
    CHECK(tape_src_open(x.b, x.n, err, sizeof(err)) == NULL);
    csw_header(&x, 2, 8000, 2, 0);
    put(&x, "\x78\x01\x03", 3);
    CHECK(tape_src_open(x.b, x.n, err, sizeof(err)) == NULL);
    csw_header(&x, 3, 8000, 1, 0);
    CHECK(tape_src_open(x.b, x.n, err, sizeof(err)) == NULL);

    /* Cut at every length and change every byte. */
    csw_header(&x, 2, 8000, 2, 7);
    put(&x, z, sizeof(z));
    for (size_t cut = 0; cut <= x.n; cut++)
    {
        s = tape_src_open(x.b, cut, NULL, 0);
        if (s != NULL)
        {
            (void)edge_count(s, &last);
            tape_src_close(s);
        }
    }
    for (size_t i = 0; i < x.n; i++)
    {
        for (unsigned v = 0; v < 256; v += 51)
        {
            buf_t y = x;

            y.b[i] = (uint8_t)v;
            s = open_buf(&y);
            if (s != NULL)
            {
                (void)edge_count(s, &last);
                tape_src_close(s);
            }
        }
    }
}

int main(void)
{
    test_capture();
    test_empty();
    test_frames();
    test_carrier_and_gaps();
    test_formats();
    test_security();
    test_unknown_and_damage();
    test_gzip();
    test_rewind_and_blocks();
    test_block_kinds();
    test_baud_range();
    test_fuzz();
    test_csw();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    puts("tape_src_test: ok");
    return 0;
}
