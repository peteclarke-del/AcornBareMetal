/* Unit tests for the picture layout planner. */
#include "bbc_scale.h"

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

/* Every pixel value: each channel keeps its share and none leaks. */
static void test_dim(void)
{
    uint16_t in16[65536];
    uint16_t out16[65536];
    uint32_t in32[3] = {0xFFFFFFFFu, 0xFF102030u, 0xFF000000u};
    uint32_t out32[3];

    for (unsigned i = 0; i < 65536; i++) {
        in16[i] = (uint16_t)i;
    }
    for (int lv = BBC_SCANLINES_LIGHT; lv <= BBC_SCANLINES_STRONG; lv++) {
        int bad = 0;

        bbc_scale_dim16(out16, in16, 65536,
                        bbc_scale_level_keep((bbc_scanlines_t)lv));
        for (unsigned i = 0; i < 65536; i++) {
            unsigned c[3] = {i >> 11, (i >> 5) & 63u, i & 31u};
            unsigned o[3] = {out16[i] >> 11, (out16[i] >> 5) & 63u,
                             out16[i] & 31u};

            for (int k = 0; k < 3; k++) {
                unsigned e = lv == BBC_SCANLINES_LIGHT
                                 ? (c[k] >> 1) + (c[k] >> 2)
                                 : (c[k] >> 2) + (c[k] >> 3);
                bad += o[k] != e;
            }
        }
        CHECK(bad == 0);
        bbc_scale_dim32(out32, in32, 3, bbc_scale_level_keep((bbc_scanlines_t)lv));
        CHECK((out32[0] >> 24) == 0xFF && (out32[2] >> 24) == 0xFF);
        CHECK(out32[2] == 0xFF000000u);
        CHECK(lv != BBC_SCANLINES_LIGHT || out32[0] == 0xFFBEBEBEu);
        CHECK(lv != BBC_SCANLINES_STRONG || out32[0] == 0xFF5E5E5Eu);
        CHECK(lv != BBC_SCANLINES_LIGHT || out32[1] == 0xFF0C1824u);
    }
    /* Every keep is the sum of its shifts, channel by channel. */
    for (unsigned keep = 0; keep < 16; keep++) {
        int bad = 0;

        bbc_scale_dim16(out16, in16, 65536, keep);
        bbc_scale_dim32(out32, in32, 2, keep);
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
        CHECK((out32[1] & 0xFFu) == ((0x30u >> 1) * ((keep >> 3) & 1u) +
                                     (0x30u >> 2) * ((keep >> 2) & 1u) +
                                     (0x30u >> 3) * ((keep >> 1) & 1u) +
                                     (0x30u >> 4) * (keep & 1u)));
    }
    /* In place works too. */
    bbc_scale_dim16(in16, in16, 65536, 12);
    CHECK(in16[0xFFFF] == 0xB5D6);
}

static void rows(const bbc_scale_plan_t *p, unsigned src_h, char *out)
{
    for (unsigned y = 0; y < p->out_h; y++) {
        out[y] = bbc_scale_row_dark(p, y, src_h) ? 'd' : 'b';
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
    bbc_scale_plan_scan(BBC_PICTURE_STRETCH, 640, 4, 1, 640, 8, MAXW, &p);
    rows(&p, 4, r);
    CHECK(strcmp(r, "bdbdbdbd") == 0);
    bbc_scale_plan_scan(BBC_PICTURE_STRETCH, 640, 4, 1, 640, 6, MAXW, &p);
    CHECK(p.out_h == 6u);
    rows(&p, 4, r);
    CHECK(strcmp(r, "bbbbbb") == 0);
    /* MODE 7 holds two rows a scanline: the second is dark at one row each,
     * and at 720 lines stretched each scanline still has a dark part. */
    bbc_scale_plan(BBC_PICTURE_4_3, 480, 500, 1, 1280, 720, MAXW, &p);
    CHECK(p.lines == 1u);
    CHECK(!bbc_scale_row_dark(&p, 0, 500) && bbc_scale_row_dark(&p, 1, 500));
    CHECK(!bbc_scale_row_dark(&p, 498, 500) &&
          bbc_scale_row_dark(&p, 499, 500));
    /* A plain stretch has no dark rows; a stretch laid out for scanlines
     * takes whole rows to the line. */
    bbc_scale_plan(BBC_PICTURE_STRETCH, 480, 500, 1, 1280, 720, MAXW, &p);
    CHECK(bbc_scale_scan_drawn(&p, 500) && !bbc_scale_row_dark(&p, 1, 500));
    bbc_scale_plan_scan(BBC_PICTURE_STRETCH, 480, 500, 1, 1280, 720, MAXW, &p);
    CHECK(p.out_w == 1280u && p.out_h == 500u && p.lines == 1u);
    CHECK(bbc_scale_row_dark(&p, 1, 500) && !bbc_scale_row_dark(&p, 2, 500));
}

/* Every source scanline of the plan has the same number of bright and dark
 * rows, the dark ones last, and no row beyond the picture is dark. */
static void check_even(bbc_picture_t mode, unsigned src_h, unsigned repeat,
                       unsigned dst_w, unsigned dst_h)
{
    bbc_scale_plan_t p;
    unsigned per = src_h > 256u ? 2u : 1u;
    unsigned scan_h = src_h / per;
    unsigned drawn;
    unsigned n;

    bbc_scale_plan_scan(mode, 640, src_h, repeat, dst_w, dst_h, MAXW, &p);
    CHECK(p.out_h <= dst_h && p.y0 + p.out_h <= dst_h);
    drawn = (unsigned)bbc_scale_scan_drawn(&p, src_h);
    if (!drawn) {
        for (unsigned y = 0; y < p.out_h; y++) {
            CHECK(!bbc_scale_row_dark(&p, y, src_h));
        }
        return;
    }
    CHECK(p.lines != 0u);
    n = p.lines * per;
    CHECK(n >= 2u && p.out_h <= scan_h * n);
    for (unsigned s = 0; s < p.out_h / n; s++) {
        for (unsigned r = 0; r < n; r++) {
            CHECK(bbc_scale_row_dark(&p, s * n + r, src_h) == (r >= n - n / 2u));
        }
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
        {BBC_PICTURE_STRETCH, 1280, 720, 512, "bdbdbdbdbdbdbdbdbdbdbdbd"},
        {BBC_PICTURE_STRETCH, 720, 576, 512, "bdbdbdbdbdbdbdbdbdbdbdbd"},
        {BBC_PICTURE_STRETCH, 1920, 1080, 1024, "bbddbbddbbddbbddbbddbbdd"},
    };

    for (unsigned i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        bbc_scale_plan_t p;
        char r[1200];

        bbc_scale_plan_scan(c[i].mode, 640, 256, 2, c[i].dst_w, c[i].dst_h,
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
    /* Under two rows a line: no scanlines, the stretch is unchanged. */
    {
        bbc_scale_plan_t p;

        bbc_scale_plan_scan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 400, MAXW,
                            &p);
        CHECK(!bbc_scale_scan_drawn(&p, 256) && p.out_h == 400u &&
              p.lines == 0u);
        bbc_scale_plan_scan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 720, MAXW,
                            &p);
        CHECK(bbc_scale_scan_drawn(&p, 256));
    }
}

/* The light a scanline loses, worked out from the geometry with no call to
 * the shade function. A scanline is 2h units tall with its dark half last, a
 * row is 2n units (n scanlines over h rows). A row loses its shade over the
 * part of it inside each scanline, so a row straddling two scanlines counts
 * for both. Each row's ideal shade is m times the part of it that is dark,
 * over its height; the chosen shades must total within one step of the ideal
 * ones over every scanline. Sums are scaled by 2n to stay whole. */
static uint64_t overlap(uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1)
{
    uint64_t lo = a0 > b0 ? a0 : b0;
    uint64_t hi = a1 < b1 ? a1 : b1;

    return hi > lo ? hi - lo : 0;
}

static void check_graded(const bbc_scale_plan_t *p, unsigned src_h,
                         bbc_scanlines_t level)
{
    unsigned n = src_h / (src_h > 256u ? 2u : 1u);
    uint64_t h = p->out_h;
    unsigned m = 16u - bbc_scale_level_keep(level);

    for (unsigned s = 0; s < n; s++) {
        uint64_t got = 0;
        uint64_t ideal = 0;
        uint64_t s0 = s * 2u * h;

        for (unsigned y = 0; y < p->out_h; y++) {
            uint64_t r0 = (uint64_t)y * 2u * n;
            uint64_t r1 = r0 + 2u * n;
            uint64_t dark = 0;
            unsigned sh = bbc_scale_row_shade(p, y, src_h, level);
            uint64_t o = overlap(r0, r1, s0, s0 + 2u * h);

            for (unsigned k = 0; k < n; k++) {
                dark += overlap(r0, r1, (2u * k + 1u) * h, (2u * k + 2u) * h);
            }
            CHECK(sh <= m);
            got += sh * o * 2u * n;
            ideal += m * dark * o;
            /* Rows wholly bright lose nothing, rows wholly dark lose all. */
            if (dark == 0u) {
                CHECK(sh == 0u);
            }
            if (dark == 2u * n) {
                CHECK(sh == m);
            }
        }
        {
            uint64_t d = got > ideal ? got - ideal : ideal - got;

            CHECK(d <= 4u * n * n);
        }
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
                uint8_t sh[4096];

                bbc_scale_plan(BBC_PICTURE_STRETCH, 640, frames[f],
                               frames[f] == 256u ? 2 : 1, sizes[z][0],
                               sizes[z][1], MAXW, &p);
                CHECK(p.out_h == sizes[z][1]);
                CHECK(bbc_scale_scan_drawn(&p, frames[f]));
                if (p.out_h % (frames[f] / (frames[f] > 256u ? 2u : 1u)) != 0u) {
                    check_graded(&p, frames[f], (bbc_scanlines_t)lv);
                }
                bbc_scale_shades(&p, frames[f], (bbc_scanlines_t)lv, sh);
                for (unsigned y = 0; y < p.out_h; y++) {
                    CHECK(sh[y] == bbc_scale_row_shade(&p, y, frames[f],
                                                       (bbc_scanlines_t)lv));
                }
            }
        }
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
            unsigned m = 16u - bbc_scale_level_keep((bbc_scanlines_t)lv);

            bbc_scale_plan(c[i].mode, 640, 256, 2, c[i].dst_w, c[i].dst_h,
                           MAXW, &p);
            for (unsigned y = 0; y < strlen(c[i].rows); y++) {
                CHECK(bbc_scale_row_shade(&p, y, 256, (bbc_scanlines_t)lv) ==
                      (c[i].rows[y] == 'd' ? m : 0u));
            }
        }
    }
    {
        bbc_scale_plan_t p;

        bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 1280, 720, MAXW, &p);
        CHECK(bbc_scale_row_shade(&p, 1, 256, BBC_SCANLINES_OFF) == 0u);
    }
}

/* Stretch draws scanlines when it has two rows to a scanline. */
static void test_drawn_stretch(void)
{
    bbc_scale_plan_t p;

    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 400, MAXW, &p);
    CHECK(!bbc_scale_scan_drawn(&p, 256));
    CHECK(bbc_scale_row_shade(&p, 3, 256, BBC_SCANLINES_STRONG) == 0u);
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
    test_rows();
    test_pinned();
    test_even();
    test_graded();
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
