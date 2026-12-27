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

/* Paint -------------------------------------------------------------------*/

#define PW 400u
#define PH 60u
#define PAPER 0x0000u
#define TEXT 0x0101u
#define DIM 0x0202u
#define WARN 0x0303u
#define LGREEN 0x0404u
#define LRED 0x0505u
#define LAMBER 0x0606u

static int ink_glyph(void *context, char c, unsigned x, unsigned y)
{
    (void)context;
    (void)y;
    /* A cell of ink in its left column for anything but a space. */
    return c != ' ' && x == 0u;
}

static uint8_t pbuf[PW * PH * 4];

static unsigned pixel(const bbc_fps_surface_t *s, unsigned x, unsigned y)
{
    const uint8_t *p = s->base + (size_t)y * s->pitch + (size_t)x * s->bytes;

    return s->bytes == 1u ? p[0] : p[0] | (unsigned)p[1] << 8;
}

static bbc_statusbar_inks_t inks_for(unsigned bytes)
{
    bbc_statusbar_inks_t k = {PAPER, TEXT, DIM, WARN,
                              {0, LGREEN, LRED, LAMBER}};

    if (bytes == 1u)
    {
        k.text = 1; k.dim = 2; k.warn = 3;
        k.led[BBC_LED_GREEN] = 4; k.led[BBC_LED_RED] = 5; k.led[BBC_LED_AMBER] = 6;
    }
    return k;
}

static bbc_status_items_t one_item(uint8_t kind, uint8_t led, uint8_t attr,
                                   uint8_t stick, unsigned x, const char *t)
{
    bbc_status_items_t it;
    bbc_status_item_t *i = &it.item[0];

    memset(&it, 0, sizeof it);
    it.count = 1;
    i->kind = kind;
    i->led = led;
    i->attr = attr;
    i->stick = stick;
    i->x = (uint16_t)x;
    i->w = kind == BBC_ITEM_LED ? 3u + (unsigned)strlen(t)
                                : (unsigned)strlen(t);
    strncpy(i->text, t, sizeof i->text - 1u);
    return it;
}

/* Count the pixels of one colour in a rectangle. */
static unsigned count(const bbc_fps_surface_t *s, unsigned x0, unsigned y0,
                      unsigned w, unsigned h, unsigned v)
{
    unsigned n = 0;

    for (unsigned y = y0; y < y0 + h; y++)
    {
        for (unsigned x = x0; x < x0 + w; x++)
        {
            n += pixel(s, x, y) == v;
        }
    }
    return n;
}

static void test_paint(unsigned bytes, unsigned scale)
{
    bbc_fps_surface_t s = {pbuf, PW * bytes, bytes, PW, PH};
    bbc_fps_style_t style = {0, 0, 0, 8, 16, 1, ink_glyph, NULL};
    bbc_statusbar_inks_t k = inks_for(bytes);
    bbc_statusbar_layout_t bar = {10, 5, 300, (16u + 4u) * scale, scale, 0};
    unsigned cell = 8u * scale;
    bbc_status_items_t it;
    unsigned lit = 0;

    memset(pbuf, 0xAB, sizeof pbuf);
    CHECK(bbc_statusbar_cells(&bar, &style) == 300u / cell);

    /* A lit green lamp: solid colour, corners cut; legend after a gap. */
    it = one_item(BBC_ITEM_LED, BBC_LED_GREEN, BBC_STATUS_ATTR_TEXT, 0, 1, "PWR");
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    /* Outside the bar nothing changes; inside it is paper or drawing. */
    CHECK(pixel(&s, 9, 10) == (bytes == 1u ? 0xABu : 0xABABu));
    CHECK(s.base[(size_t)4 * s.pitch + 10 * bytes] == 0xAB);
    CHECK(s.base[(size_t)(5 + bar.h) * s.pitch + 10 * bytes] == 0xAB);
    CHECK(pixel(&s, 10, 5) == PAPER);
    lit = count(&s, 10 + cell, 5, 2 * cell, bar.h, k.led[BBC_LED_GREEN]);
    /* The lamp is 12 x 8 glyph pixels with four corners cut. */
    CHECK(lit == (12u * 8u - 4u) * scale * scale);
    /* The legend's ink is at the third cell on. */
    CHECK(count(&s, 10 + 4 * cell, 5, 3 * cell, bar.h, k.text) ==
          3u * 16u * scale * scale);
    CHECK(count(&s, 10, 5, cell, bar.h, k.led[BBC_LED_GREEN]) == 0u);

    /* The other colours. */
    it = one_item(BBC_ITEM_LED, BBC_LED_RED, BBC_STATUS_ATTR_DIM, 0, 1, "X");
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    CHECK(count(&s, 10, 5, 300, bar.h, k.led[BBC_LED_RED]) ==
          (12u * 8u - 4u) * scale * scale);
    CHECK(count(&s, 10, 5, 300, bar.h, k.dim) == 16u * scale * scale);
    it = one_item(BBC_ITEM_LED, BBC_LED_AMBER, BBC_STATUS_ATTR_WARN, 0, 1, "X");
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    CHECK(count(&s, 10, 5, 300, bar.h, k.led[BBC_LED_AMBER]) ==
          (12u * 8u - 4u) * scale * scale);
    CHECK(count(&s, 10, 5, 300, bar.h, k.warn) == 16u * scale * scale);

    /* Off: an outline in dim, no fill. */
    it = one_item(BBC_ITEM_LED, BBC_LED_OFF, BBC_STATUS_ATTR_TEXT, 0, 1, "");
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    CHECK(count(&s, 10, 5, 300, bar.h, k.dim) ==
          (2u * 10u + 2u * 6u) * scale * scale);
    CHECK(count(&s, 10, 5, 300, bar.h, k.led[BBC_LED_GREEN]) == 0u);

    /* Text alone has no lamp. */
    it = one_item(BBC_ITEM_TEXT, 0, BBC_STATUS_ATTR_TEXT, 0, 3, "ab");
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    CHECK(count(&s, 10 + 3 * cell, 5, 2 * cell, bar.h, k.text) ==
          2u * 16u * scale * scale);
    CHECK(count(&s, 10, 5, 3 * cell, bar.h, PAPER) ==
          3u * cell * bar.h);

    /* A stick: lit directions green, fire red, the rest outlined. */
    it = one_item(BBC_ITEM_STICK, 0, BBC_STATUS_ATTR_TEXT,
                  BBC_STATUS_JOY_UP | BBC_STATUS_JOY_FIRE, 1, "J1");
    it.item[0].w = 2 + 1 + BBC_ITEM_STICK_CELLS;
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    CHECK(count(&s, 10, 5, 300, bar.h, k.led[BBC_LED_GREEN]) ==
          4u * 4u * scale * scale);
    CHECK(count(&s, 10, 5, 300, bar.h, k.led[BBC_LED_RED]) ==
          8u * 8u * scale * scale);
    /* Three outlined squares of 4 x 4 have 12 edge pixels each. */
    CHECK(count(&s, 10, 5, 300, bar.h, k.dim) ==
          3u * 12u * scale * scale);
    it.item[0].stick = 0;
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    CHECK(count(&s, 10, 5, 300, bar.h, k.led[BBC_LED_GREEN]) == 0u);
    CHECK(count(&s, 10, 5, 300, bar.h, k.dim) ==
          (4u * 12u + 28u) * scale * scale);
}

/* Only the items that changed are painted: a marker pixel written into a
 * steady item's rectangle survives, one in a changed item's does not. */
static void test_paint_partial(void)
{
    bbc_fps_surface_t s = {pbuf, PW * 2u, 2u, PW, PH};
    bbc_fps_style_t style = {0, 0, 0, 8, 16, 1, ink_glyph, NULL};
    bbc_statusbar_inks_t k = inks_for(2);
    bbc_statusbar_layout_t bar = {0, 0, 300, 20, 1, 0};
    bbc_status_items_t a;
    bbc_status_items_t b;

    memset(pbuf, 0, sizeof pbuf);
    a = one_item(BBC_ITEM_LED, BBC_LED_OFF, BBC_STATUS_ATTR_TEXT, 0, 1, "A");
    a.count = 2;
    a.item[1] = a.item[0];
    a.item[1].x = 10;
    a.item[1].text[0] = 'B';
    bbc_statusbar_paint(&s, &style, &k, &a, NULL, &bar);
    /* Mark a pixel inside each item that the painter leaves as paper. */
    ((uint16_t *)(void *)(pbuf + 19 * s.pitch))[9] = 0x7777u;
    ((uint16_t *)(void *)(pbuf + 19 * s.pitch))[81] = 0x7777u;
    b = a;
    b.item[1].led = BBC_LED_GREEN;
    bbc_statusbar_paint(&s, &style, &k, &b, &a, &bar);
    CHECK(pixel(&s, 9, 19) == 0x7777u);  /* steady: untouched */
    CHECK(pixel(&s, 81, 19) == PAPER);   /* changed: repainted */
    CHECK(count(&s, 80, 0, 40, 20, LGREEN) == 12u * 8u - 4u);
    /* An item that goes leaves paper. */
    b.count = 1;
    bbc_statusbar_paint(&s, &style, &k, &b, &a, &bar);
    CHECK(count(&s, 80, 0, 80, 20, PAPER) == 80u * 20u);
    CHECK(pixel(&s, 9, 19) == 0x7777u);
    /* A bar drawn from nothing clears what was there. */
    bbc_statusbar_paint(&s, &style, &k, &b, NULL, &bar);
    CHECK(pixel(&s, 9, 19) == PAPER);
}

/* A bar off the surface or a surface of the wrong depth draws nothing. */
static void test_paint_refused(void)
{
    bbc_fps_surface_t s = {pbuf, PW * 2u, 2u, PW, PH};
    bbc_fps_style_t style = {0, 0, 0, 8, 16, 1, ink_glyph, NULL};
    bbc_statusbar_inks_t k = inks_for(2);
    bbc_statusbar_layout_t bar = {0, 50, 300, 20, 1, 0};
    bbc_status_items_t it = one_item(BBC_ITEM_TEXT, 0, 0, 0, 1, "A");

    memset(pbuf, 0xAB, sizeof pbuf);
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    CHECK(pbuf[50 * s.pitch] == 0xAB);
    bar.y = 0;
    s.bytes = 3;
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    CHECK(pbuf[0] == 0xAB);
    s.bytes = 2;
    style.glyph = NULL;
    bbc_statusbar_paint(&s, &style, &k, &it, NULL, &bar);
    CHECK(pbuf[0] == 0xAB);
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
    test_paint(1, 1);
    test_paint(2, 1);
    test_paint(4, 1);
    test_paint(2, 2);
    test_paint_partial();
    test_paint_refused();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("statusbar tests passed\n");
    return 0;
}
