#include "tape_src.h"
#include "tape_wav.h"

#include <math.h>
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

typedef struct
{
    uint8_t *p;
    size_t n;
} buf_t;

static void put(buf_t *b, const void *d, size_t n)
{
    b->p = realloc(b->p, b->n + n);
    memcpy(b->p + b->n, d, n);
    b->n += n;
}

static void put16(buf_t *b, unsigned v)
{
    uint8_t d[2] = {(uint8_t)v, (uint8_t)(v >> 8)};

    put(b, d, 2);
}

static void put32(buf_t *b, uint32_t v)
{
    put16(b, v & 0xFFFFu);
    put16(b, v >> 16);
}

typedef struct
{
    unsigned tag, channels, rate, bits;
    int extensible;
    int list_first;
    unsigned data_len_field; /* 0: the real length */
    unsigned tone_hz;
    unsigned cycles;
} spec_t;

/* A WAV of a sine tone, 70 percent of full scale. */
static buf_t make_wav(const spec_t *s)
{
    buf_t b = {NULL, 0};
    unsigned frame = s->channels * s->bits / 8u;
    unsigned frames = s->tone_hz != 0
                          ? s->cycles * s->rate / s->tone_hz
                          : 0;
    unsigned fmt_len = s->extensible ? 40 : 16;
    unsigned data_len = frames * frame;

    put(&b, "RIFF", 4);
    put32(&b, 0);
    put(&b, "WAVE", 4);
    if (s->list_first)
    {
        put(&b, "LIST", 4);
        put32(&b, 5);
        put(&b, "abcde\0", 6); /* odd length, padded */
    }
    put(&b, "fmt ", 4);
    put32(&b, fmt_len);
    put16(&b, s->extensible ? 0xFFFEu : s->tag);
    put16(&b, s->channels);
    put32(&b, s->rate);
    put32(&b, s->rate * frame);
    put16(&b, frame);
    put16(&b, s->bits);
    if (s->extensible)
    {
        put16(&b, 22);
        put16(&b, s->bits);
        put32(&b, 4);
        put16(&b, s->tag);
        put(&b, "\0\0\0\0\x10\0\x80\0\0\xAA\0\x38\x9B\x71", 14);
    }
    put(&b, "data", 4);
    put32(&b, s->data_len_field != 0 ? s->data_len_field : data_len);
    for (unsigned i = 0; i < frames; i++)
    {
        double v = 0.7 * sin(2.0 * 3.14159265358979 * s->tone_hz * i / s->rate);

        for (unsigned c = 0; c < s->channels; c++)
        {
            if (s->bits == 8)
            {
                uint8_t d = (uint8_t)(128 + (int)(v * 127));

                put(&b, &d, 1);
            }
            else
            {
                put16(&b, (unsigned)(int16_t)(v * 32767) & 0xFFFFu);
            }
        }
    }
    return b;
}

static spec_t spec(unsigned rate, unsigned channels, unsigned bits)
{
    spec_t s = {1, channels, rate, bits, 0, 0, 0, 2400, 600};

    return s;
}

/* Edge count and mean spacing of a tape. */
static size_t run(tape_src_t *t, double *gap, uint64_t *last)
{
    uint64_t e, first = 0, prev = 0;
    size_t n = 0;

    while (tape_src_peek(t, &e))
    {
        CHECK(e > prev || n == 0);
        if (n == 0)
        {
            first = e;
        }
        prev = e;
        n++;
        tape_src_advance(t);
    }
    *gap = n > 1 ? (double)(prev - first) / (double)(n - 1) : 0;
    *last = prev;
    return n;
}

static void expect_tone(const spec_t *s, int line)
{
    buf_t b = make_wav(s);
    char err[64] = "";
    tape_src_t *t = tape_src_open(b.p, b.n, err, sizeof(err));
    double gap;
    uint64_t last;
    size_t n;

    if (t == NULL)
    {
        printf("FAIL line %d: %s\n", line, err);
        failures++;
        free(b.p);
        return;
    }
    n = run(t, &gap, &last);
    /* 600 cycles of 2400 Hz is 1200 half cycles; the decoder loses the
     * first couple while it settles. */
    CHECK(n > 1180 && n < 1202);
    CHECK(fabs(gap - 16e6 / 4800.0) < 20.0);
    CHECK(tape_src_length(t) > 16000000u / 4u - 1000u);
    tape_src_rewind(t);
    CHECK(tape_src_position(t) == 0);
    {
        double gap2;
        uint64_t last2;
        size_t n2 = run(t, &gap2, &last2);

        CHECK(n2 == n && last2 == last);
    }
    tape_src_close(t);
    free(b.p);
}

static void test_formats(void)
{
    spec_t s;

    s = spec(22050, 1, 16);
    expect_tone(&s, __LINE__);
    s = spec(44100, 2, 16);
    expect_tone(&s, __LINE__);
    s = spec(8000, 1, 8);
    expect_tone(&s, __LINE__);
    s = spec(11025, 2, 8);
    expect_tone(&s, __LINE__);
    s = spec(22050, 1, 16);
    s.extensible = 1;
    expect_tone(&s, __LINE__);
    s = spec(22050, 1, 16);
    s.list_first = 1;
    expect_tone(&s, __LINE__);
    s = spec(22050, 1, 16);
    s.data_len_field = 0xFFFFFFFFu;
    expect_tone(&s, __LINE__);
}

static void expect_refused(const spec_t *s, const char *why, int line)
{
    buf_t b = make_wav(s);
    char err[64] = "";
    tape_src_t *t = tape_src_open(b.p, b.n, err, sizeof(err));

    if (t != NULL || strstr(err, why) == NULL)
    {
        printf("FAIL line %d: expected \"%s\", got \"%s\"\n", line, why, err);
        failures++;
    }
    tape_src_close(t);
    free(b.p);
}

static void test_refused(void)
{
    spec_t s = spec(22050, 1, 16);

    s.tag = 3; /* float */
    expect_refused(&s, "not PCM", __LINE__);
    s = spec(22050, 1, 24);
    expect_refused(&s, "not supported", __LINE__);
    s = spec(22050, 3, 16);
    expect_refused(&s, "not supported", __LINE__);
    s = spec(4000, 1, 16);
    expect_refused(&s, "rate", __LINE__);
    s = spec(96000, 1, 16);
    expect_refused(&s, "rate", __LINE__);
}

static void test_damage(void)
{
    spec_t s = spec(22050, 1, 16);
    buf_t b = make_wav(&s);
    char err[64];

    /* Every prefix either opens (and plays to its end) or fails cleanly. */
    for (size_t n = 0; n < b.n; n += (n < 80 ? 1 : 997))
    {
        tape_src_t *t = tape_src_open(b.p, n, err, sizeof(err));
        uint64_t e;

        while (t != NULL && tape_src_peek(t, &e))
        {
            tape_src_advance(t);
        }
        tape_src_close(t);
    }
    /* Every header byte flipped. */
    for (size_t i = 0; i < 60; i++)
    {
        uint8_t keep = b.p[i];
        tape_src_t *t;
        uint64_t e;

        for (unsigned v = 0; v < 256; v += 51)
        {
            b.p[i] = (uint8_t)v;
            t = tape_src_open(b.p, b.n, err, sizeof(err));
            for (int k = 0; t != NULL && k < 200 && tape_src_peek(t, &e); k++)
            {
                tape_src_advance(t);
            }
            tape_src_close(t);
        }
        b.p[i] = keep;
    }
    /* A data length past the end of the file is cut to the file. */
    s.data_len_field = 0x7FFFFFFFu;
    free(b.p);
    b = make_wav(&s);
    expect_tone(&s, __LINE__);
    free(b.p);
}

typedef struct
{
    const uint8_t *p;
    size_t n;
    unsigned calls;
    size_t biggest;
} mem_t;

static int mem_read(void *ctx, uint64_t off, void *buf, size_t len)
{
    mem_t *m = (mem_t *)ctx;

    m->calls++;
    if (len > m->biggest)
    {
        m->biggest = len;
    }
    if (off > m->n || len > m->n - off)
    {
        return -1;
    }
    memcpy(buf, m->p + off, len);
    return 0;
}

/* A file played through the read callback is read in small pieces, and
 * plays the same as one played from memory. */
static void test_stream(void)
{
    spec_t s = spec(44100, 2, 16);
    buf_t b = make_wav(&s);
    mem_t m = {b.p, b.n, 0, 0};
    tape_src_t *mem = tape_src_open(b.p, b.n, NULL, 0);
    tape_src_t *str = tape_src_open_stream(mem_read, &m, b.n, NULL, 0);
    uint64_t a, c;
    size_t n = 0;

    CHECK(mem != NULL && str != NULL);
    while (mem != NULL && str != NULL && tape_src_peek(mem, &a))
    {
        CHECK(tape_src_peek(str, &c) && a == c);
        tape_src_advance(mem);
        tape_src_advance(str);
        n++;
    }
    CHECK(n > 1000);
    CHECK(m.calls > 30);
    CHECK(m.biggest <= TAPE_WAV_STEP);
    tape_src_close(mem);
    tape_src_close(str);
    CHECK(tape_src_open_stream(mem_read, &m, 5, NULL, 0) == NULL);
    free(b.p);
}

/* Failing reads end the tape rather than loop. */
static int bad_read(void *ctx, uint64_t off, void *buf, size_t len)
{
    if (off >= 44)
    {
        return -1;
    }
    return mem_read(ctx, off, buf, len);
}

static void test_read_failure(void)
{
    spec_t s = spec(22050, 1, 16);
    buf_t b = make_wav(&s);
    mem_t m = {b.p, b.n, 0, 0};
    tape_src_t *t = tape_src_open_stream(bad_read, &m, b.n, NULL, 0);
    uint64_t e;

    CHECK(t != NULL);
    CHECK(t != NULL && !tape_src_peek(t, &e));
    tape_src_close(t);
    free(b.p);
}

int main(void)
{
    test_formats();
    test_refused();
    test_damage();
    test_stream();
    test_read_failure();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    puts("tape_wav_test: ok");
    return 0;
}
