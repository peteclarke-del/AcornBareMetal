/* Unit tests for the frame rate counter and its overlay. */
#include "bbc_fps.h"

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

#define FIELD_US 20000u

/* Run n fields, each FIELD_US after the last, from time *t. */
static int run(bbc_fps_t *fps, uint64_t *t, int n, int presented, int late)
{
    int changed = 0;

    for (int i = 0; i < n; i++) {
        *t += FIELD_US;
        changed |= bbc_fps_field(fps, *t, 1, presented, late);
    }
    return changed;
}

static void test_rate(void)
{
    bbc_fps_t fps;
    uint64_t t = 5000;

    bbc_fps_reset(&fps);
    CHECK(fps.text[0] == '\0');
    /* The first field only starts the clock. */
    CHECK(bbc_fps_field(&fps, t, 1, 1, 0) == 0);
    CHECK(run(&fps, &t, 49, 1, 0) == 0 && fps.text[0] == '\0');
    CHECK(run(&fps, &t, 1, 1, 0) == 1);
    CHECK(strcmp(fps.text, "SPD 100%  50.0 fps") == 0 && fps.red == 0);
    /* The same reading is not reported twice. */
    CHECK(run(&fps, &t, 50, 1, 0) == 0);
    CHECK(strcmp(fps.text, "SPD 100%  50.0 fps") == 0);

    /* Fields not presented do not count. */
    CHECK(run(&fps, &t, 5, 0, 1) == 0);
    CHECK(run(&fps, &t, 45, 1, 0) == 1);
    CHECK(strcmp(fps.text, "SPD 100%  45.0 fps") == 0 && fps.red == 1);

    /* The next clean second goes back to normal. */
    CHECK(run(&fps, &t, 50, 1, 0) == 1);
    CHECK(strcmp(fps.text, "SPD 100%  50.0 fps") == 0 && fps.red == 0);

    /* One late field anywhere in the second is enough. */
    CHECK(run(&fps, &t, 20, 1, 0) == 0);
    CHECK(run(&fps, &t, 1, 1, 1) == 0);
    CHECK(run(&fps, &t, 29, 1, 0) == 1);
    CHECK(strcmp(fps.text, "SPD 100%  50.0 fps") == 0 && fps.red == 1);

    /* The rate is the fields over the time they took. */
    bbc_fps_reset(&fps);
    t = 0;
    CHECK(bbc_fps_field(&fps, t, 1, 1, 0) == 0);
    for (int i = 1; i <= 60; i++) {
        (void)bbc_fps_field(&fps, (uint64_t)i * 16667u, 1, 1, 0);
    }
    CHECK(strcmp(fps.text, "SPD 120%  60.0 fps") == 0);

    /* A reset forgets the reading and starts a new second. */
    bbc_fps_reset(&fps);
    CHECK(fps.text[0] == '\0' && !fps.started);
    t = 900000000u;
    CHECK(bbc_fps_field(&fps, t, 1, 1, 0) == 0);
    CHECK(run(&fps, &t, 25, 1, 0) == 0);
    CHECK(run(&fps, &t, 25, 1, 0) == 1 && strcmp(fps.text, "SPD 100%  50.0 fps") == 0);
}

#define CELL_W 8
#define CELL_H 16

static char seen[48];
static unsigned seen_n;

/* Every pixel is ink except the cell's first column. */
static int glyph(void *context, char c, unsigned x, unsigned y)
{
    (void)context;
    if (x == 0 && y == 0 && seen_n < sizeof(seen) - 1) {
        seen[seen_n++] = c;
    }
    return x != 0;
}

#define PAPER 0x00u
#define INK 0x07u
#define LATE 0x01u

static void test_draw(unsigned bytes, unsigned scale)
{
    enum { W = 640, H = 512 };
    static uint8_t px[W * H * 4];
    bbc_fps_surface_t s = {px, W * bytes, bytes, W, H};
    bbc_fps_style_t st = {INK, LATE, PAPER, CELL_W, CELL_H, scale, glyph,
                          NULL};
    bbc_fps_t fps;
    unsigned panel_w = (18 * CELL_W + 4) * scale;
    unsigned panel_h = (CELL_H + 4) * scale;
    unsigned x0 = W - 4 * scale - panel_w;
    unsigned y0 = 4 * scale;
    unsigned ink = 0;
    unsigned paper = 0;
    unsigned outside = 0;
    uint64_t t = 0;

    bbc_fps_reset(&fps);
    memset(px, 0xAA, sizeof(px));
    bbc_fps_draw(&s, &st, &fps, W, 0);
    CHECK(px[0] == 0xAA && px[(W - 1) * bytes] == 0xAA);

    (void)bbc_fps_field(&fps, t, 1, 1, 0);
    run(&fps, &t, 50, 1, 0);
    seen_n = 0;
    memset(seen, 0, sizeof(seen));
    bbc_fps_draw(&s, &st, &fps, W, 0);
    CHECK(strcmp(seen, "SPD 100%  50.0 fps") == 0);
    for (unsigned y = 0; y < H; y++) {
        for (unsigned x = 0; x < W; x++) {
            uint32_t v = px[((size_t)y * W + x) * bytes];
            int in = x >= x0 && x < x0 + panel_w && y >= y0 &&
                     y < y0 + panel_h;

            if (!in) {
                outside += v != 0xAA;
            } else if (v == INK) {
                ink++;
            } else if (v == PAPER) {
                paper++;
            } else {
                outside++;
            }
        }
    }
    CHECK(outside == 0);
    /* Seven of every eight columns of each cell are ink. */
    CHECK(ink == 18u * 7u * CELL_H * scale * scale);
    CHECK(ink + paper == panel_w * panel_h);
    /* Nothing else was touched, and the panel sits at the top right. */
    CHECK(px[((size_t)y0 * W + x0) * bytes] == PAPER);
    CHECK(px[((size_t)(y0 + panel_h - 1) * W + x0 + panel_w - 1) * bytes] ==
          PAPER);
    CHECK(px[((size_t)(y0 + 2 * scale) * W + x0 + 3 * scale) * bytes] == INK);

    /* The panel area is what draw() covers. */
    {
        bbc_fps_rect_t r = {0};

        CHECK(bbc_fps_panel(&s, &st, &fps, W, 0, &r) == 1);
        CHECK(r.x == x0 && r.y == y0 && r.w == panel_w && r.h == panel_h);
    }

    /* A late second draws in the other colour. */
    run(&fps, &t, 50, 1, 1);
    CHECK(fps.red == 1);
    bbc_fps_draw(&s, &st, &fps, W, 0);
    CHECK(px[((size_t)(y0 + 2 * scale) * W + x0 + 3 * scale) * bytes] ==
          LATE);
    CHECK(px[((size_t)y0 * W + x0) * bytes] == PAPER);

    /* A panel that does not fit is not drawn. */
    memset(px, 0xAA, sizeof(px));
    bbc_fps_draw(&s, &st, &fps, 20, 0);
    CHECK(px[0] == 0xAA);
    {
        bbc_fps_rect_t r;

        CHECK(bbc_fps_panel(&s, &st, &fps, 20, 0, &r) == 0);
    }
}

static void test_two_lines(void)
{
    enum { W = 640, H = 512 };
    static uint8_t px[W * H];
    bbc_fps_surface_t s = {px, W, 1, W, H};
    bbc_fps_style_t st = {INK, LATE, PAPER, CELL_W, CELL_H, 1, glyph, NULL};
    bbc_fps_t fps;
    bbc_fps_rect_t r;
    uint64_t t = 0;

    bbc_fps_reset(&fps);
    CHECK(bbc_fps_lines(&fps) == 0 && bbc_fps_chars(&fps) == 0);
    (void)bbc_fps_field(&fps, t, 1, 1, 0);
    run(&fps, &t, 50, 1, 0);
    CHECK(bbc_fps_lines(&fps) == 1 && bbc_fps_chars(&fps) == 18);
    CHECK(bbc_fps_panel(&s, &st, &fps, W, 0, &r) && r.h == CELL_H + 4);
    strcpy(fps.text2, "2.00 MHz  Pi 1400");
    CHECK(bbc_fps_lines(&fps) == 2 && bbc_fps_chars(&fps) == 18);
    CHECK(bbc_fps_panel(&s, &st, &fps, W, 0, &r) && r.h == 2 * CELL_H + 4);
    seen_n = 0;
    memset(seen, 0, sizeof(seen));
    bbc_fps_draw(&s, &st, &fps, W, 0);
    CHECK(strcmp(seen, "SPD 100%  50.0 fps2.00 MHz  Pi 1400") == 0);
    /* A line longer than the first widens the panel. */
    strcpy(fps.text2, "16.00 MHz  Pi 2400 x");
    CHECK(bbc_fps_chars(&fps) == 20);
    /* A reset drops both lines. */
    bbc_fps_reset(&fps);
    CHECK(bbc_fps_lines(&fps) == 0 && fps.text2[0] == '\0');
}

int main(void)
{
    test_rate();
    test_two_lines();
    for (unsigned bytes = 1; bytes <= 4; bytes *= 2) {
        test_draw(bytes, 1);
        test_draw(bytes, 2);
    }
    if (failures != 0) {
        printf("fps: %d failures\n", failures);
        return 1;
    }
    printf("fps: all tests passed\n");
    return 0;
}
