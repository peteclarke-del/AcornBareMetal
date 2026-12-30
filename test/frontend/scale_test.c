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

        bbc_scale_dim16(out16, in16, 65536, (bbc_scanlines_t)lv);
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
        bbc_scale_dim32(out32, in32, 3, (bbc_scanlines_t)lv);
        CHECK((out32[0] >> 24) == 0xFF && (out32[2] >> 24) == 0xFF);
        CHECK(out32[2] == 0xFF000000u);
        CHECK(lv != BBC_SCANLINES_LIGHT || out32[0] == 0xFFBEBEBEu);
        CHECK(lv != BBC_SCANLINES_STRONG || out32[0] == 0xFF5E5E5Eu);
        CHECK(lv != BBC_SCANLINES_LIGHT || out32[1] == 0xFF0C1824u);
    }
    /* In place works too. */
    bbc_scale_dim16(in16, in16, 65536, BBC_SCANLINES_LIGHT);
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
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 4, 1, 640, 8, MAXW, &p);
    rows(&p, 4, r);
    CHECK(strcmp(r, "bdbdbdbd") == 0);
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 4, 1, 640, 6, MAXW, &p);
    rows(&p, 4, r);
    CHECK(strcmp(r, "bbbbbb") == 0);
    /* MODE 7 holds two rows a scanline: the second is dark at one row each,
     * and at 720 lines stretched each scanline still has a dark part. */
    bbc_scale_plan(BBC_PICTURE_4_3, 480, 500, 1, 1280, 720, MAXW, &p);
    CHECK(p.lines == 1u);
    CHECK(!bbc_scale_row_dark(&p, 0, 500) && bbc_scale_row_dark(&p, 1, 500));
    CHECK(!bbc_scale_row_dark(&p, 498, 500) &&
          bbc_scale_row_dark(&p, 499, 500));
    bbc_scale_plan(BBC_PICTURE_STRETCH, 480, 500, 1, 1280, 720, MAXW, &p);
    {
        unsigned dark = 0;

        for (unsigned y = 0; y < p.out_h; y++) {
            dark += (unsigned)bbc_scale_row_dark(&p, y, 500);
        }
        CHECK(dark > p.out_h / 3u && dark < p.out_h * 2u / 3u);
    }
}

/* The expression the integer plans used before the rule was shared. */
static int old_integer_dark(const bbc_scale_plan_t *p, unsigned y,
                            unsigned src_h)
{
    unsigned per = src_h > 256u ? 2u : 1u;
    unsigned n = p->lines * per;

    return n >= 2u && y % n >= n - n / 2u;
}

/* Walk a plan: each source scanline has floor(k / 2) dark rows at the end of
 * its span, and the integer plans match the earlier pattern. */
static void check_even(bbc_picture_t mode, unsigned w, unsigned h,
                       unsigned src_h, unsigned repeat, unsigned dst_w,
                       unsigned dst_h)
{
    bbc_scale_plan_t p;
    unsigned per = src_h > 256u ? 2u : 1u;
    unsigned scan_h = src_h / per;
    unsigned drawn;
    unsigned y = 0;

    (void)h;
    bbc_scale_plan(mode, w, src_h, repeat, dst_w, dst_h, MAXW, &p);
    drawn = (unsigned)bbc_scale_scan_drawn(&p, src_h);
    for (unsigned s = 0; s < scan_h; s++) {
        unsigned end = ((s + 1u) * p.out_h + scan_h - 1u) / scan_h;
        unsigned k = end - y;
        unsigned dark = 0;

        for (unsigned r = 0; r < k; r++, y++) {
            int d = bbc_scale_row_dark(&p, y, src_h);

            if (p.lines != 0u) {
                CHECK(d == old_integer_dark(&p, y, src_h));
            }
            dark += (unsigned)d;
            CHECK(!d || drawn);
            CHECK(!d || r >= k - k / 2u);
        }
        CHECK(dark == (drawn ? k / 2u : 0u));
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
        {BBC_PICTURE_STRETCH, 1280, 720, 720, "bbdbbdbbdbbdbbdbdbbdbbdb"},
        {BBC_PICTURE_STRETCH, 1920, 1080, 1080, "bbbddbbddbbddbbddbbbddbb"},
    };

    for (unsigned i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        bbc_scale_plan_t p;
        char r[1200];

        bbc_scale_plan(c[i].mode, 640, 256, 2, c[i].dst_w, c[i].dst_h, MAXW, &p);
        CHECK(p.out_h == c[i].out_h);
        rows(&p, 256, r);
        CHECK(strncmp(r, c[i].rows, strlen(c[i].rows)) == 0);
    }
}

static void test_even(void)
{
    static const unsigned sizes[][2] = {{1280, 720}, {1920, 1080}};
    static const bbc_picture_t modes[] = {BBC_PICTURE_4_3, BBC_PICTURE_WHOLE,
                                          BBC_PICTURE_STRETCH};

    for (unsigned z = 0; z < 2; z++) {
        for (unsigned m = 0; m < 3; m++) {
            check_even(modes[m], 640, 256, 256, 2, sizes[z][0], sizes[z][1]);
            check_even(modes[m], 480, 500, 500, 1, sizes[z][0], sizes[z][1]);
        }
    }
    /* Stretch at 720 gives each of 256 lines one dark row. */
    {
        bbc_scale_plan_t p;
        unsigned dark = 0;

        bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 720, MAXW, &p);
        for (unsigned y = 0; y < p.out_h; y++) {
            dark += (unsigned)bbc_scale_row_dark(&p, y, 256);
        }
        CHECK(dark == 256u);
    }
    /* Under two rows a line: off, and said to be. */
    {
        bbc_scale_plan_t p;

        bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 400, MAXW, &p);
        CHECK(!bbc_scale_scan_drawn(&p, 256));
        bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1280, 720, MAXW, &p);
        CHECK(bbc_scale_scan_drawn(&p, 256));
    }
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
    test_empty();
    if (failures != 0) {
        printf("scale: %d failures\n", failures);
        return 1;
    }
    printf("scale: all tests passed\n");
    return 0;
}
