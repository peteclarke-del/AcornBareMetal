#include "tape_pcm.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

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
    uint32_t rate;
    double amp;
    double offset;
    double polarity;
    double speed;
    double noise;
    int square;
} wave_t;

/* A tone of the given frequency for the given time, appended to buf. */
static size_t tone(int16_t *buf, size_t n, const wave_t *w, double hz,
                   double seconds)
{
    size_t count = (size_t)(seconds * w->rate);
    double phase = 0;

    for (size_t i = 0; i < count; i++)
    {
        double v = sin(phase);
        double r = ((double)rand() / RAND_MAX - 0.5) * 2.0 * w->noise;

        if (w->square)
        {
            v = v >= 0 ? 1.0 : -1.0;
        }
        v = v * w->amp * w->polarity + w->offset + r;
        buf[n + i] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
        phase += 2.0 * 3.14159265358979323846 * hz * w->speed / w->rate;
    }
    return n + count;
}

/* Push everything, popping edges as the queue fills. Returns the edge count
 * and keeps them. */
static size_t decode(uint32_t rate, const int16_t *buf, size_t n,
                     uint64_t *edges, size_t cap)
{
    tape_pcm_t p = {0};
    size_t used = 0, count = 0;

    if (tape_pcm_init(&p, rate) != 0)
    {
        CHECK(!"init");
        return 0;
    }
    while (used < n)
    {
        used += tape_pcm_push(&p, buf + used, n - used);
        while (count < cap && tape_pcm_pop(&p, &edges[count]))
        {
            count++;
        }
    }
    return count;
}

/* Mean interval of the middle edges, in ticks. */
static double mean_gap(const uint64_t *e, size_t n)
{
    size_t a = n / 4, b = n - n / 4;

    return (double)(e[b - 1] - e[a]) / (double)(b - 1 - a);
}

static void check_tones(const wave_t *w, const char *label)
{
    enum { MAX = 400000 };
    static int16_t buf[MAX];
    static uint64_t e[MAX];
    size_t n = tone(buf, 0, w, 2400.0, 0.25);
    size_t count = decode(w->rate, buf, n, e, MAX);
    double want = 16e6 / 4800.0 / w->speed;
    double got = count > 8 ? mean_gap(e, count) : 0;

    if (!(count > 8 && fabs(got - want) < want * 0.01))
    {
        printf("FAIL %s 2400 Hz: %zu edges, gap %.1f want %.1f\n", label,
               count, got, want);
        failures++;
    }
    for (size_t i = 1; i < count; i++)
    {
        CHECK(e[i] > e[i - 1]);
    }
    n = tone(buf, 0, w, 1200.0, 0.25);
    count = decode(w->rate, buf, n, e, MAX);
    want = 16e6 / 2400.0 / w->speed;
    got = count > 8 ? mean_gap(e, count) : 0;
    if (!(count > 8 && fabs(got - want) < want * 0.01))
    {
        printf("FAIL %s 1200 Hz: %zu edges, gap %.1f want %.1f\n", label,
               count, got, want);
        failures++;
    }
}

static void test_rates(void)
{
    static const uint32_t rates[] = {8000, 11025, 22050, 44100, 48000};

    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++)
    {
        wave_t w = {rates[i], 20000, 0, 1, 1, 0, 0};
        char label[40];

        snprintf(label, sizeof(label), "sine %u", (unsigned)rates[i]);
        check_tones(&w, label);
        w.square = 1;
        snprintf(label, sizeof(label), "square %u", (unsigned)rates[i]);
        check_tones(&w, label);
    }
}

static void test_conditions(void)
{
    wave_t base = {22050, 20000, 0, 1, 1, 0, 0};
    wave_t w;

    w = base;
    w.polarity = -1;
    check_tones(&w, "inverted");
    w = base;
    w.amp = 900;
    check_tones(&w, "quiet");
    w = base;
    w.amp = 8000;
    w.offset = 14000;
    check_tones(&w, "dc offset");
    w = base;
    w.amp = 9000;
    w.offset = -12000;
    check_tones(&w, "negative dc offset");
    w = base;
    w.noise = 1500;
    check_tones(&w, "noise");
    w = base;
    w.speed = 1.04;
    check_tones(&w, "4% fast");
    w.speed = 0.96;
    check_tones(&w, "4% slow");
}

static void test_silence(void)
{
    static int16_t buf[44100];
    static uint64_t e[100];
    wave_t w = {44100, 60, 0, 1, 1, 40, 0};
    size_t n = tone(buf, 0, &w, 1000.0, 0.5);

    CHECK(decode(44100, buf, n, e, 100) == 0);
    for (size_t i = 0; i < n; i++)
    {
        buf[i] = 5000;
    }
    CHECK(decode(44100, buf, n, e, 100) == 0);
}

/* A gap of silence between two tones: edge time keeps counting through it. */
static void test_gap(void)
{
    enum { MAX = 100000 };
    static int16_t buf[MAX];
    static uint64_t e[MAX];
    wave_t w = {22050, 15000, 0, 1, 1, 0, 0};
    wave_t q = {22050, 0, 0, 1, 1, 0, 0};
    size_t n = tone(buf, 0, &w, 2400.0, 0.1);
    size_t a, count;

    n = tone(buf, n, &q, 100.0, 0.5);
    a = n;
    n = tone(buf, n, &w, 2400.0, 0.1);
    count = decode(22050, buf, n, e, MAX);
    CHECK(count > 100);
    for (size_t i = 1; i < count; i++)
    {
        if (e[i] - e[i - 1] > 16000000u / 4)
        {
            CHECK(e[i] >= (uint64_t)(0.6 * 16e6 * 0.9));
            CHECK(e[i] <= (uint64_t)((double)a / 22050.0 * 16e6 + 16e6 * 0.11));
            return;
        }
    }
    CHECK(!"gap seen");
}

/* Pushing stops at a full queue and the rest can be pushed after popping. */
static void test_bounded(void)
{
    static int16_t buf[22050];
    wave_t w = {22050, 20000, 0, 1, 1, 0, 0};
    size_t n = tone(buf, 0, &w, 2400.0, 1.0);
    tape_pcm_t p = {0};
    size_t used;
    uint64_t e;

    CHECK(tape_pcm_init(&p, 22050) == 0);
    used = tape_pcm_push(&p, buf, n);
    CHECK(used < n);
    CHECK(tape_pcm_ready(&p));
    CHECK(tape_pcm_level(&p) > 100);
    CHECK(tape_pcm_pop(&p, &e));
    CHECK(tape_pcm_push(&p, buf + used, n - used) > 0);
    CHECK(tape_pcm_init(&p, 7999) != 0);
    CHECK(tape_pcm_init(&p, 48001) != 0);
}

int main(void)
{
    test_rates();
    test_conditions();
    test_silence();
    test_gap();
    test_bounded();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("tape_pcm: all tests passed\n");
    return 0;
}
