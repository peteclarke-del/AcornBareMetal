#define _GNU_SOURCE
/* Unit tests for the picture layout planner. */
#include "bbc_scale.h"

#define _USE_MATH_DEFINES
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

#define MAXW 4096u

static uint8_t shade_buf[4096];

/* The shade of one row at one level. */
static unsigned shade_at(const bbc_scale_plan_t *p, unsigned y, unsigned src_h,
                         bbc_scanlines_t level)
{
    bbc_scale_shades(p, src_h, level, shade_buf);
    return shade_buf[y];
}

static void test_4_3(void)
{
    bbc_scale_plan_t p;

    bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 1920, 1080, MAXW, &p);
    CHECK(p.scale_x == 2 && p.lines == 4);
    CHECK(p.out_w == 1280 && p.out_h == 1024);
    CHECK(p.x0 == 320 && p.y0 == 28);

    bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 1280, 720, MAXW, &p);
    CHECK(p.scale_x == 1 && p.lines == 2);
    CHECK(p.out_w == 640 && p.out_h == 512 && p.x0 == 320 && p.y0 == 104);

    /* A screen smaller than the frame is clipped, not scaled down. */
    bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 600, 400, MAXW, &p);
    CHECK(p.scale_x == 1 && p.out_w == 600 && p.out_h == 400);
    CHECK(p.x0 == 0 && p.y0 == 0);
}

static void test_whole(void)
{
    bbc_scale_plan_t p;

    /* Axes scale independently: 3 wide, 2 high in rows of 512 source. */
    bbc_scale_plan(BBC_PICTURE_WHOLE, 640, 256, 2, 1920, 1080, MAXW, &p);
    CHECK(p.scale_x == 3 && p.lines == 4);
    CHECK(p.out_w == 1920 && p.out_h == 1024 && p.x0 == 0 && p.y0 == 28);

    bbc_scale_plan(BBC_PICTURE_WHOLE, 320, 256, 2, 1280, 720, MAXW, &p);
    CHECK(p.scale_x == 4 && p.lines == 2);
    CHECK(p.out_w == 1280 && p.out_h == 512);

    bbc_scale_plan(BBC_PICTURE_WHOLE, 640, 512, 1, 400, 300, MAXW, &p);
    CHECK(p.scale_x == 1 && p.lines == 1 && p.out_w == 400 && p.out_h == 300);
}

static void test_stretch(void)
{
    bbc_scale_plan_t p;
    uint16_t map[1920];

    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1920, 1080, MAXW, &p);
    CHECK(p.scale_x == 0 && p.lines == 0);
    CHECK(p.out_w == 1920 && p.out_h == 1080 && p.x0 == 0 && p.y0 == 0);

    bbc_scale_xmap(map, p.out_w, 640);
    CHECK(map[0] == 0 && map[1919] == 639 && map[3] == 1 && map[2] == 0);
    for (unsigned x = 1; x < p.out_w; x++) {
        CHECK(map[x] >= map[x - 1] && map[x] - map[x - 1] <= 1);
    }
    CHECK(bbc_scale_srcrow(&p, 0, 256) == 0);
    CHECK(bbc_scale_srcrow(&p, 1079, 256) == 255);

    /* The line buffer caps the width and the picture is centred. */
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 3840, 2160, MAXW, &p);
    CHECK(p.out_w == 3840 && p.x0 == 0 && p.out_h == 2160);
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 3840, 2160, 3000, &p);
    CHECK(p.out_w == 3000 && p.x0 == 420);
}

/* Every pixel value: each channel keeps keep / 64 of itself, rounded, and
 * nothing leaks into the next channel. */
static void test_dim(void)
{
    static uint16_t in16[65536], out16[65536];
    uint32_t in32[3] = {0xFFFFFFFFu, 0xFF102030u, 0xFF000000u};
    uint32_t out32[3];

    for (unsigned i = 0; i < 65536; i++) {
        in16[i] = (uint16_t)i;
    }
    for (unsigned keep = 0; keep <= 64; keep++) {
        int bad = 0;

        bbc_scale_dim16(out16, in16, 65536, keep);
        for (unsigned i = 0; i < 65536; i++) {
            unsigned c[3] = {i >> 11, (i >> 5) & 63u, i & 31u};
            unsigned o[3] = {out16[i] >> 11, (out16[i] >> 5) & 63u,
                             out16[i] & 31u};

            for (int k = 0; k < 3; k++) {
                bad += o[k] != (unsigned)floor(c[k] * keep / 64.0 + 0.5);
            }
        }
        CHECK(bad == 0);
        bbc_scale_dim32(out32, in32, 3, keep);
        CHECK((out32[0] >> 24) == 0xFF && (out32[2] >> 24) == 0xFF);
        CHECK(out32[2] == 0xFF000000u);
        CHECK((out32[0] & 255u) == (unsigned)floor(255 * keep / 64.0 + 0.5));
        CHECK(((out32[1] >> 8) & 255u) ==
              (unsigned)floor(0x20 * keep / 64.0 + 0.5));
        CHECK((out32[1] & 255u) == (unsigned)floor(0x30 * keep / 64.0 + 0.5));
    }
    bbc_scale_dim32(out32, in32, 3, 48);
    CHECK(out32[0] == 0xFFBFBFBFu);
    /* In place works too, and keep 16 is the colour itself. */
    bbc_scale_dim16(in16, in16, 65536, 48);
    CHECK(in16[0xFFFF] == 0xBDF7);
    bbc_scale_dim16(in16, in16, 65536, 64);
    CHECK(in16[0xFFFF] == 0xBDF7);
}

/* Rows to a scanline: whole or graded. */
static void test_graded_flag(void)
{
    bbc_scale_plan_t p;

    bbc_scale_plan(BBC_PICTURE_WHOLE, 640, 256, 2, 1280, 720, MAXW, &p);
    CHECK(!bbc_scale_graded(&p, 256));
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 1024, MAXW, &p);
    CHECK(!bbc_scale_graded(&p, 256));
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 720, MAXW, &p);
    CHECK(bbc_scale_graded(&p, 256));
}

/* The sixteenth dim of an ungraded plan is the sum of shifts, channel by
 * channel: strong (6/16) and light (12/16) keep what they always did. */
static void test_trim(void)
{
    static uint16_t in16[65536], out16[65536];
    uint32_t in32[2] = {0xFFFFFFFFu, 0xFF102030u};
    uint32_t out32[2];

    for (unsigned i = 0; i < 65536; i++) {
        in16[i] = (uint16_t)i;
    }
    for (unsigned keep = 0; keep < 16; keep++) {
        int bad = 0;

        bbc_scale_trim16(out16, in16, 65536, keep);
        bbc_scale_trim32(out32, in32, 2, keep);
        for (unsigned i = 0; i < 65536; i++) {
            unsigned c[3] = {i >> 11, (i >> 5) & 63u, i & 31u};
            unsigned o[3] = {out16[i] >> 11, (out16[i] >> 5) & 63u,
                             out16[i] & 31u};

            for (int k = 0; k < 3; k++) {
                unsigned e = 0;

                for (unsigned t = 1; t <= 4; t++) {
                    e += (keep >> (4 - t)) & 1u ? c[k] >> t : 0u;
                }
                bad += o[k] != e;
            }
        }
        CHECK(bad == 0);
        CHECK((out32[0] >> 24) == 0xFF);
        CHECK((out32[1] & 0xFFu) == ((0x30u >> 1) * ((keep >> 3) & 1u) +
                                     (0x30u >> 2) * ((keep >> 2) & 1u) +
                                     (0x30u >> 3) * ((keep >> 1) & 1u) +
                                     (0x30u >> 4) * (keep & 1u)));
    }
    bbc_scale_trim16(out16, in16, 65536, 6);
    CHECK(((out16[0xF800] >> 11) & 31u) == 10u);
    bbc_scale_trim32(out32, in32, 2, 12);
    CHECK(out32[0] == 0xFFBEBEBEu && out32[1] == 0xFF0C1824u);
}

/* Whether each row of the plan is dimmed at all. */
static void rows(const bbc_scale_plan_t *p, unsigned src_h, char *out)
{
    bbc_scale_shades(p, src_h, BBC_SCANLINES_STRONG, shade_buf);
    for (unsigned y = 0; y < p->out_h; y++) {
        out[y] = shade_buf[y] != 0u ? 'd' : 'b';
    }
    out[p->out_h] = '\0';
}

static void test_rows(void)
{
    bbc_scale_plan_t p;
    char r[64];

    /* One row per line: nothing to dim. */
    bbc_scale_plan(BBC_PICTURE_4_3, 640, 4, 1, 640, 512, MAXW, &p);
    rows(&p, 4, r);
    CHECK(strcmp(r, "bbbb") == 0);
    /* Doubled lines: the lower row is dark. */
    bbc_scale_plan(BBC_PICTURE_4_3, 640, 4, 2, 640, 512, MAXW, &p);
    rows(&p, 4, r);
    CHECK(strcmp(r, "bdbdbdbd") == 0);
    /* Doubled lines at scale 2: the lower half of each group. */
    bbc_scale_plan(BBC_PICTURE_4_3, 640, 2, 2, 1280, 1024, MAXW, &p);
    rows(&p, 2, r);
    CHECK(strcmp(r, "bbddbbdd") == 0);
    /* Single lines at scale 2. */
    bbc_scale_plan(BBC_PICTURE_4_3, 640, 3, 1, 1280, 1024, MAXW, &p);
    rows(&p, 3, r);
    CHECK(strcmp(r, "bdbdbd") == 0);
    /* Stretched: only with room for two rows a line. */
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 4, 1, 640, 8, MAXW, &p);
    rows(&p, 4, r);
    CHECK(strcmp(r, "bdbdbdbd") == 0);
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 4, 1, 640, 6, MAXW, &p);
    CHECK(p.out_h == 6u);
    rows(&p, 4, r);
    CHECK(strcmp(r, "bbbbbb") == 0);
    /* MODE 7 holds two rows a scanline: the second is dark at one row each,
     * and at 720 lines stretched each scanline still has a dark part. */
    bbc_scale_plan(BBC_PICTURE_4_3, 480, 500, 1, 1280, 720, MAXW, &p);
    CHECK(p.lines == 1u);
    CHECK(shade_at(&p, 0, 500, BBC_SCANLINES_STRONG) == 0u && shade_at(&p, 1, 500, BBC_SCANLINES_STRONG) != 0u);
    CHECK(shade_at(&p, 498, 500, BBC_SCANLINES_STRONG) == 0u && shade_at(&p, 499, 500, BBC_SCANLINES_STRONG) != 0u);
    /* A stretch keeps the whole screen and grades its rows. */
    bbc_scale_plan(BBC_PICTURE_STRETCH, 480, 500, 1, 1280, 720, MAXW, &p);
    CHECK(p.out_w == 1280u && p.out_h == 720u && p.lines == 0u);
    CHECK(bbc_scale_scan_drawn(&p, 500));
}

/* Every source scanline of a plan with a whole number of rows to it has the
 * same number of bright and dark rows, the dark ones last. Other plans are
 * graded; test_graded covers them. */
static void check_even(bbc_picture_t mode, unsigned src_h, unsigned repeat,
                       unsigned dst_w, unsigned dst_h)
{
    bbc_scale_plan_t p;
    unsigned scans = src_h / (src_h > 256u ? 2u : 1u);
    unsigned n;

    bbc_scale_plan(mode, 640, src_h, repeat, dst_w, dst_h, MAXW, &p);
    CHECK(p.out_h <= dst_h && p.y0 + p.out_h <= dst_h);
    bbc_scale_shades(&p, src_h, BBC_SCANLINES_STRONG, shade_buf);
    if (!bbc_scale_scan_drawn(&p, src_h)) {
        for (unsigned y = 0; y < p.out_h; y++) {
            CHECK(shade_buf[y] == 0u);
        }
        return;
    }
    if (p.out_h % scans != 0u) {
        return;
    }
    n = p.out_h / scans;
    CHECK(n >= 2u);
    for (unsigned y = 0; y < p.out_h; y++) {
        CHECK((shade_buf[y] != 0u) == (y % n >= n - n / 2u));
    }
}

/* Literal patterns of the first rows of a 256 line picture, pinned so the
 * rule cannot drift with the code that derives it. */
static void test_pinned(void)
{
    static const struct {
        bbc_picture_t mode;
        unsigned dst_w, dst_h, out_h;
        const char *rows;
    } c[] = {
        {BBC_PICTURE_4_3, 1280, 720, 512, "bdbdbdbdbdbdbdbdbdbdbdbd"},
        {BBC_PICTURE_WHOLE, 1280, 720, 512, "bdbdbdbdbdbdbdbdbdbdbdbd"},
        {BBC_PICTURE_4_3, 1920, 1080, 1024, "bbddbbddbbddbbddbbddbbdd"},
        {BBC_PICTURE_STRETCH, 1024, 768, 768, "bbdbbdbbdbbdbbdbbdbbdbbd"},
    };

    for (unsigned i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        bbc_scale_plan_t p;
        char r[1200];

        bbc_scale_plan(c[i].mode, 640, 256, 2, c[i].dst_w, c[i].dst_h,
                            MAXW, &p);
        CHECK(p.out_h == c[i].out_h);
        CHECK(p.y0 == (c[i].dst_h - c[i].out_h) / 2u);
        rows(&p, 256, r);
        CHECK(strncmp(r, c[i].rows, strlen(c[i].rows)) == 0);
    }
}

/* Every frame shape and screen the menu can produce. */
static void test_even(void)
{
    static const unsigned sizes[][2] = {{1280, 720}, {1920, 1080}, {720, 576},
                                        {1280, 1024}, {640, 480}};
    static const struct { unsigned h, repeat; } frames[] = {
        {256, 2}, {256, 1}, {500, 1}, {512, 1}, {250, 1}};
    static const bbc_picture_t modes[] = {BBC_PICTURE_4_3, BBC_PICTURE_WHOLE,
                                          BBC_PICTURE_STRETCH};

    for (unsigned z = 0; z < 5; z++) {
        for (unsigned m = 0; m < 3; m++) {
            for (unsigned f = 0; f < 5; f++) {
                check_even(modes[m], frames[f].h, frames[f].repeat,
                           sizes[z][0], sizes[z][1]);
            }
        }
    }
}

/* Row light from the geometry alone, with pow() and no call to the shade
 * code. A scanline is 2h units tall, its dark half last; a row is 2n units
 * (n scanlines over h rows) and shows the bright and dark light in proportion
 * to how much of it the dark halves cover. */
static double ideal_light(unsigned h, unsigned n, unsigned y, double dark)
{
    double cover = 0.0;

    for (unsigned k = 0; k < n; k++) {
        double lo = (2.0 * k + 1.0) * h, hi = (2.0 * k + 2.0) * h;
        double r0 = 2.0 * n * y, r1 = r0 + 2.0 * n;
        double a = lo > r0 ? lo : r0, b = hi < r1 ? hi : r1;

        cover += b > a ? b - a : 0.0;
    }
    cover /= 2.0 * n;
    return (1.0 - cover) + cover * dark;
}

/* The largest light component of the rows with a period over 8 rows, as a
 * share of the mean: what shows as a band moving down the screen. */
static double ripple(const double *light, unsigned h)
{
    double mean = 0.0, best = 0.0;

    for (unsigned y = 0; y < h; y++) {
        mean += light[y];
    }
    mean /= h;
    for (unsigned k = 1; k < h / 2u; k++) {
        double re = 0.0, im = 0.0;

        if ((double)h / k <= 8.0) {
            break;
        }
        for (unsigned y = 0; y < h; y++) {
            re += light[y] * cos(2.0 * M_PI * k * y / h);
            im += light[y] * sin(2.0 * M_PI * k * y / h);
        }
        best = fmax(best, 2.0 * hypot(re, im) / h);
    }
    return best / mean;
}

static void check_graded(const bbc_scale_plan_t *p, unsigned src_h,
                         bbc_scanlines_t level)
{
    static double got[4096], want[4096];
    unsigned n = src_h / (src_h > 256u ? 2u : 1u);
    unsigned h = p->out_h;
    unsigned keep = bbc_scale_level_keep(level);
    double dark = pow(keep / 64.0, 2.2);
    double err = 0.0, step = 0.0;

    bbc_scale_shades(p, src_h, level, shade_buf);
    for (unsigned k = 0; k < 64; k++) {
        step = fmax(step, pow((k + 1) / 64.0, 2.2) - pow(k / 64.0, 2.2));
    }
    for (unsigned y = 0; y < h; y++) {
        double ideal = ideal_light(h, n, y, dark);

        CHECK(shade_buf[y] <= 64u - keep);
        got[y] = pow((64.0 - shade_buf[y]) / 64.0, 2.2);
        want[y] = ideal;
        err += got[y] - ideal;
        /* Rows wholly bright lose nothing, rows wholly dark lose all. */
        if (ideal > 1.0 - 1e-9) {
            CHECK(shade_buf[y] == 0u);
        }
        if (ideal < dark + 1e-9) {
            CHECK(shade_buf[y] == 64u - keep);
        }
        /* No run of rows from the top is off by more than a step. */
        CHECK(fabs(err) <= step);
    }
    /* Under 1.5%, or no worse than the ideal grading itself, whose own
     * geometry beats when a scanline is not a whole number of rows. */
    {
        double r = ripple(got, h), ri = ripple(want, h);

        CHECK(r < 0.015 || r < ri + 0.003);
    }
}

static void test_graded(void)
{
    static const unsigned sizes[][2] = {{1280, 720}, {1920, 1080}, {720, 576},
                                        {1024, 768}};
    static const unsigned frames[] = {256, 500};

    for (unsigned z = 0; z < 4; z++) {
        for (unsigned f = 0; f < 2; f++) {
            for (unsigned lv = BBC_SCANLINES_LIGHT; lv <= BBC_SCANLINES_STRONG;
                 lv++) {
                bbc_scale_plan_t p;

                bbc_scale_plan(BBC_PICTURE_STRETCH, 640, frames[f],
                               frames[f] == 256u ? 2 : 1, sizes[z][0],
                               sizes[z][1], MAXW, &p);
                CHECK(p.out_h == sizes[z][1]);
                CHECK(bbc_scale_scan_drawn(&p, frames[f]));
                if (p.out_h % (frames[f] / (frames[f] > 256u ? 2u : 1u)) != 0u) {
                    check_graded(&p, frames[f], (bbc_scanlines_t)lv);
                }
            }
        }
    }
}

/* The light table is the display response at each sixteenth. */
static void test_light_table(void)
{
    for (unsigned k = 0; k <= 64; k++) {
        double want = 65536.0 * pow(k / 64.0, 2.2);

        CHECK(fabs(bbc_scale_light[k] - want) <= 1.0);
    }
}

/* Whole-number plans and an exact-fit stretch give the whole bright and dark
 * rows they always have. */
static void test_shade_whole(void)
{
    static const struct {
        bbc_picture_t mode;
        unsigned dst_w, dst_h;
        const char *rows;
    } c[] = {
        {BBC_PICTURE_4_3, 1280, 720, "bdbdbdbdbdbd"},
        {BBC_PICTURE_WHOLE, 1280, 720, "bdbdbdbdbdbd"},
        {BBC_PICTURE_4_3, 1920, 1080, "bbddbbddbbdd"},
        {BBC_PICTURE_STRETCH, 1024, 768, "bbdbbdbbdbbd"},
    };

    for (unsigned i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        for (unsigned lv = BBC_SCANLINES_LIGHT; lv <= BBC_SCANLINES_STRONG;
             lv++) {
            bbc_scale_plan_t p;
            unsigned m = 64u - bbc_scale_level_keep((bbc_scanlines_t)lv);

            bbc_scale_plan(c[i].mode, 640, 256, 2, c[i].dst_w, c[i].dst_h,
                           MAXW, &p);
            for (unsigned y = 0; y < strlen(c[i].rows); y++) {
                CHECK(shade_at(&p, y, 256, (bbc_scanlines_t)lv) ==
                      (c[i].rows[y] == 'd' ? m : 0u));
            }
        }
    }
    /* A 500-row frame is 250 scanlines of two rows: 1000 rows is four to a
     * scanline, two bright then two dark. */
    for (unsigned lv = BBC_SCANLINES_LIGHT; lv <= BBC_SCANLINES_STRONG; lv++) {
        static const char rows[] = "bbddbbddbbdd";
        bbc_scale_plan_t p;
        unsigned m = 64u - bbc_scale_level_keep((bbc_scanlines_t)lv);

        bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 500, 1, 1280, 1000, MAXW, &p);
        for (unsigned y = 0; y < strlen(rows); y++) {
            CHECK(shade_at(&p, y, 500, (bbc_scanlines_t)lv) ==
                  (rows[y] == 'd' ? m : 0u));
        }
    }
    {
        bbc_scale_plan_t p;

        bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 1280, 720, MAXW, &p);
        CHECK(shade_at(&p, 1, 256, BBC_SCANLINES_OFF) == 0u);
    }
}

/* Stretch draws scanlines when it has two rows to a scanline. */
static void test_drawn_stretch(void)
{
    bbc_scale_plan_t p;

    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 400, MAXW, &p);
    CHECK(!bbc_scale_scan_drawn(&p, 256));
    CHECK(shade_at(&p, 3, 256, BBC_SCANLINES_STRONG) == 0u);
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 512, MAXW, &p);
    CHECK(bbc_scale_scan_drawn(&p, 256));
    bbc_scale_plan(BBC_PICTURE_STRETCH, 480, 500, 1, 1280, 499, MAXW, &p);
    CHECK(!bbc_scale_scan_drawn(&p, 500));
    bbc_scale_plan(BBC_PICTURE_STRETCH, 480, 500, 1, 1280, 500, MAXW, &p);
    CHECK(bbc_scale_scan_drawn(&p, 500));
}

static void test_empty(void)
{
    bbc_scale_plan_t p;

    bbc_scale_plan(BBC_PICTURE_STRETCH, 0, 256, 2, 1920, 1080, MAXW, &p);
    CHECK(p.out_w == 0 && p.out_h == 0);
    bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 0, 0, MAXW, &p);
    CHECK(p.out_w == 0 && p.out_h == 0);
}

int main(void)
{
    test_4_3();
    test_whole();
    test_stretch();
    test_dim();
    test_trim();
    test_graded_flag();
    test_rows();
    test_pinned();
    test_even();
    test_graded();
    test_light_table();
    test_shade_whole();
    test_drawn_stretch();
    test_empty();
    if (failures != 0) {
        printf("scale: %d failures\n", failures);
        return 1;
    }
    printf("scale: all tests passed\n");
    return 0;
}
