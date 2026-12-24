/* Unit tests for the notice line drawn over the picture. */
#include "bbc_toast.h"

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

#define INK 0x11u
#define PAPER 0x22u
#define CELL_W 8u
#define CELL_H 8u

/* 'X' is solid ink, anything else is blank. */
static int glyph(void *context, char c, unsigned x, unsigned y)
{
    (void)context;
    (void)x;
    (void)y;
    return c == 'X';
}

static void test_draw(unsigned bytes, unsigned scale)
{
    enum { W = 640, H = 512 };
    static uint8_t px[W * H * 4];
    bbc_fps_surface_t s = {px, W * bytes, bytes, W, H};
    bbc_fps_style_t st = {INK, INK, PAPER, CELL_W, CELL_H, scale, glyph,
                          NULL};
    bbc_fps_rect_t r = {0, 0, 0, 0};
    unsigned w = (5 * CELL_W + 4) * scale;
    unsigned h = (CELL_H + 4) * scale;
    unsigned ink = 0;
    unsigned paper = 0;
    unsigned outside = 0;

    memset(px, 0xAA, sizeof(px));
    CHECK(bbc_toast_rect(&s, &st, "XXabc", 100, 500, 480, &r));
    CHECK(r.w == w && r.h == h);
    CHECK(r.x == 100 + (400 - w) / 2 && r.y == 480 - 4 * scale - h);
    bbc_toast_draw(&s, &st, "XXabc", 100, 500, 480);
    for (unsigned y = 0; y < H; y++) {
        for (unsigned x = 0; x < W; x++) {
            uint32_t v = px[((size_t)y * W + x) * bytes];
            int in = x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;

            if (!in) {
                outside += v != 0xAA;
            } else if (v == INK) {
                ink++;
            } else if (v == PAPER) {
                paper++;
            }
        }
    }
    CHECK(outside == 0);
    CHECK(ink == 2 * CELL_W * CELL_H * scale * scale);
    CHECK(ink + paper == w * h);
}

static void test_fit(void)
{
    enum { W = 640, H = 512 };
    static uint8_t px[W * H];
    bbc_fps_surface_t s = {px, W, 1, W, H};
    bbc_fps_style_t st = {INK, INK, PAPER, CELL_W, CELL_H, 1, glyph, NULL};
    bbc_fps_rect_t r = {0, 0, 0, 0};
    char big[200];

    /* Long text is cut to the width available. */
    memset(big, 'a', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';
    CHECK(bbc_toast_rect(&s, &st, big, 0, 640, 512, &r));
    CHECK(r.w == (79 * CELL_W + 4) && r.x == (640 - r.w) / 2);
    CHECK(bbc_toast_rect(&s, &st, big, 100, 140, 512, &r));
    CHECK(r.w == 4 * CELL_W + 4 && r.x >= 100 && r.x + r.w <= 140);
    /* Nothing to draw, or nowhere to draw it. */
    CHECK(!bbc_toast_rect(&s, &st, "", 0, 640, 512, &r));
    CHECK(!bbc_toast_rect(&s, &st, "a", 100, 100, 512, &r));
    CHECK(!bbc_toast_rect(&s, &st, "a", 0, 640, 8, &r));
    CHECK(!bbc_toast_rect(&s, &st, "a", 0, 700, 512, &r));
    CHECK(!bbc_toast_rect(&s, &st, "a", 0, 6, 512, &r));
}

int main(void)
{
    for (unsigned bytes = 1; bytes <= 4; bytes *= 2) {
        test_draw(bytes, 1);
        test_draw(bytes, 2);
    }
    test_fit();
    if (failures != 0) {
        printf("toast: %d failures\n", failures);
        return 1;
    }
    printf("toast: all tests passed\n");
    return 0;
}
