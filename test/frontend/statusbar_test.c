#include "bbc_statusbar.h"

#include <stdio.h>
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

static bbc_scale_plan_t plan_for(bbc_picture_t mode, unsigned w, unsigned h)
{
    bbc_scale_plan_t p;

    bbc_scale_plan(mode, 640, 256, 2, w, h, 1920, &p);
    return p;
}

static void test_scale(void)
{
    CHECK(bbc_statusbar_scale(640) == 1u);
    CHECK(bbc_statusbar_scale(1280) == 1u);
    CHECK(bbc_statusbar_scale(1439) == 1u);
    CHECK(bbc_statusbar_scale(1440) == 2u);
    CHECK(bbc_statusbar_scale(1920) == 2u);
}

/* A screen wider than the bar buffer gets no bar and no shifted picture. */
static void test_too_wide(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_4_3, 1280, 720);
    bbc_scale_plan_t before = p;
    bbc_statusbar_layout_t b;

    CHECK(bbc_statusbar_layout(BBC_STATUSBAR_MAX_WIDTH + 1u, 720, &p, &b) == 0);
    CHECK(memcmp(&p, &before, sizeof p) == 0);
    CHECK(bbc_statusbar_layout(BBC_STATUSBAR_MAX_WIDTH, 720, &p, &b) == 1);
}

/* 720p leaves 104 rows above and below a 4:3 picture: no change. */
static void test_720p(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_4_3, 1280, 720);
    bbc_scale_plan_t before = p;
    bbc_statusbar_layout_t b;

    CHECK(bbc_statusbar_layout(1280, 720, &p, &b) == 1);
    CHECK(b.x == 0 && b.w == 1280 && b.h == 16 && b.y == 704);
    CHECK(b.overlap == 0);
    CHECK(p.y0 == before.y0 && p.out_h == before.out_h);
}

/* 1080p: the 1280x1024 picture sits 28 rows down; a double size bar needs
 * 32, so the picture moves up 4 and nothing is covered. */
static void test_1080p(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_4_3, 1920, 1080);
    bbc_statusbar_layout_t b;

    CHECK(p.out_h == 1024 && p.y0 == 28);
    CHECK(bbc_statusbar_layout(1920, 1080, &p, &b) == 1);
    CHECK(b.scale == 2 && b.h == 32 && b.y == 1048);
    CHECK(b.overlap == 0);
    CHECK(p.y0 == 24);
    CHECK(p.y0 + p.out_h <= b.y);
}

/* A picture that fills the screen cannot move: the bar covers its bottom. */
static void test_full(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_STRETCH, 1280, 720);
    bbc_statusbar_layout_t b;

    CHECK(p.y0 == 0 && p.out_h == 720);
    CHECK(bbc_statusbar_layout(1280, 720, &p, &b) == 1);
    CHECK(b.overlap == 16);
    CHECK(p.y0 == 0);

    p = plan_for(BBC_PICTURE_STRETCH, 1920, 1080);
    CHECK(bbc_statusbar_layout(1920, 1080, &p, &b) == 1);
    CHECK(b.overlap == 32 && b.y == 1048);
}

/* 576 lines: the 512 line picture has 32 rows to spare. */
static void test_576(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_4_3, 720, 576);
    bbc_statusbar_layout_t b;

    CHECK(bbc_statusbar_layout(720, 576, &p, &b) == 1);
    CHECK(b.y == 560 && b.overlap == 0);
    CHECK(p.y0 + p.out_h <= b.y);
}

/* Whatever the plan, the bar is on the screen and the overlap is exactly
 * the part of the picture below its top edge. */
static void test_sizes(void)
{
    static const unsigned sizes[][2] = {
        {640, 480}, {720, 576}, {800, 600}, {1024, 768}, {1280, 720},
        {1280, 1024}, {1366, 768}, {1600, 900}, {1920, 1080}, {1920, 1200},
        {2560, 1440}, {3840, 2160}};

    for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; i++)
    {
        for (int mode = 0; mode < BBC_PICTURE_COUNT; mode++)
        {
            unsigned w = sizes[i][0];
            unsigned h = sizes[i][1];
            bbc_scale_plan_t p = plan_for((bbc_picture_t)mode, w, h);
            bbc_scale_plan_t before = p;
            bbc_statusbar_layout_t b = {0, 0, 0, 0, 0, 0};
            unsigned bottom;

            CHECK(bbc_statusbar_layout(w, h, &p, &b) == 1);
            CHECK(b.y + b.h == h && b.x == 0 && b.w == w);
            CHECK(p.y0 <= before.y0 && p.x0 == before.x0);
            CHECK(p.out_h == before.out_h);
            bottom = p.y0 + p.out_h;
            CHECK(b.overlap == (bottom > b.y ? bottom - b.y : 0u));
            if (bottom + (before.y0 - p.y0) <= b.y)
            {
                CHECK(p.y0 == before.y0);
            }
        }
    }
}

/* A glyph that is ink for any character but a space, in a 1 pixel border
 * free 8 x 16 cell. */
static int glyph(void *context, char c, unsigned x, unsigned y)
{
    (void)context;
    (void)x;
    (void)y;
    return c != ' ';
}

static void test_draw(unsigned bytes, unsigned scale)
{
    static uint8_t buf[2000 * 40 * 4];
    bbc_fps_surface_t s = {buf, 2000u * bytes, bytes, 2000u, 40u};
    bbc_fps_style_t style = {0, 0, 0, 8, 16, 1, glyph, NULL};
    bbc_statusbar_colours_t col = {0x0000u, {0x1111u, 0x2222u, 0x3333u, 0x4444u,
                                             0x5555u, 0x6666u}};
    bbc_statusbar_layout_t bar = {0, 4, 2000, 16u * scale, scale, 0};
    bbc_status_cells_t cells;
    unsigned strip = BBC_STATUS_COLS * 8u * scale;
    unsigned lead = (2000u - strip) / 2u;

    memset(buf, 0xAB, sizeof buf);
    memset(cells.ch, ' ', sizeof cells.ch);
    memset(cells.attr, BBC_STATUS_ATTR_TEXT, sizeof cells.attr);
    cells.ch[0] = 'A';
    cells.attr[0] = BBC_STATUS_ATTR_ON;
    cells.ch[79] = 'Z';
    cells.attr[79] = BBC_STATUS_ATTR_WRITE;
    bbc_statusbar_draw(&s, &style, &col, &cells, &bar);
    for (unsigned y = 0; y < 40; y++)
    {
        for (unsigned x = 0; x < 2000; x++)
        {
            const uint8_t *p = buf + (size_t)y * s.pitch + (size_t)x * bytes;
            uint32_t v = p[0] | (bytes > 1 ? (uint32_t)p[1] << 8 : 0u);
            int inside = y >= 4 && y < 4 + bar.h;

            if (!inside)
            {
                CHECK(p[0] == 0xAB);
            }
            else if (x >= lead && x < lead + 8u * scale)
            {
                CHECK(v == (bytes == 1 ? 0x33u : 0x3333u));
            }
            else if (x >= lead + strip - 8u * scale && x < lead + strip)
            {
                CHECK(v == (bytes == 1 ? 0x55u : 0x5555u));
            }
            else
            {
                CHECK(v == 0u);
            }
        }
    }
    /* A font cell taller than the bar, as on the Pi (19 rows), is cut. */
    memset(buf, 0xAB, sizeof buf);
    bar.y = 4;
    style.cell_h = 19;
    bbc_statusbar_draw(&s, &style, &col, &cells, &bar);
    CHECK(buf[(size_t)4 * s.pitch + (size_t)lead * bytes] == 0x33u);
    CHECK(buf[(size_t)(4 + bar.h) * s.pitch] == 0xAB);
    style.cell_h = 16;
    /* A bar off the surface draws nothing. */
    memset(buf, 0xAB, sizeof buf);
    bar.y = 30;
    bbc_statusbar_draw(&s, &style, &col, &cells, &bar);
    CHECK(buf[(size_t)30 * s.pitch] == 0xAB);
}

static void test_ink(void)
{
    CHECK(bbc_statusbar_ink(BBC_STATUS_ATTR_TEXT) == 0);
    CHECK(bbc_statusbar_ink(BBC_STATUS_ATTR_DIM) == 1);
    CHECK(bbc_statusbar_ink(BBC_STATUS_ATTR_ON) == 2);
    CHECK(bbc_statusbar_ink(BBC_STATUS_ATTR_READ) == 2);
    CHECK(bbc_statusbar_ink(BBC_STATUS_ATTR_WRITE) == 3);
    CHECK(bbc_statusbar_ink(BBC_STATUS_ATTR_WARN) == 3);
    CHECK(bbc_statusbar_ink(200) == 0);
}

static void test_empty(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_4_3, 1280, 720);
    bbc_statusbar_layout_t b;

    CHECK(bbc_statusbar_layout(0, 720, &p, &b) == 0);
    CHECK(bbc_statusbar_layout(1280, 8, &p, &b) == 0);
}

int main(void)
{
    test_scale();
    test_720p();
    test_too_wide();
    test_1080p();
    test_full();
    test_576();
    test_sizes();
    test_empty();
    test_ink();
    test_draw(2, 1);
    test_draw(2, 2);
    test_draw(4, 1);
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("statusbar tests passed\n");
    return 0;
}
