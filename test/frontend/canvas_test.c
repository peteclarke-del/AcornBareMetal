/* Unit tests for the remote display's canvas. */
#include "bbc_canvas.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

#define AT(canvas, x, y) (canvas)[(y) * BBC_CANVAS_WIDTH + (x)]

static void test_frame(void)
{
    static uint8_t canvas[BBC_CANVAS_WIDTH * BBC_CANVAS_HEIGHT];
    bbc_frame_t *frame = calloc(1, sizeof(*frame));

    CHECK(frame != NULL);
    memset(canvas, 9, sizeof(canvas));
    /* 320 x 100 bitmap lines, each shown twice: 200 rows centred. */
    frame->width = 320;
    frame->height = 100;
    frame->line_repeat = 2;
    for (int y = 0; y < 100; y++) {
        for (int x = 0; x < 320; x++) {
            frame->pixels[y * 320 + x] = (uint8_t)(1 + (x + y) % 7);
        }
    }
    bbc_canvas_frame(canvas, frame);
    CHECK(AT(canvas, 0, 0) == 0 && AT(canvas, 639, 511) == 0);
    CHECK(AT(canvas, 159, 155) == 0 && AT(canvas, 160, 155) == 0);
    CHECK(AT(canvas, 160, 156) == 1 && AT(canvas, 160, 157) == 1);
    CHECK(AT(canvas, 161, 158) == 1 + (1 + 1) % 7);
    CHECK(AT(canvas, 479, 355) == 1 + (319 + 99) % 7);
    CHECK(AT(canvas, 480, 355) == 0 && AT(canvas, 479, 356) == 0);

    /* A full teletext field fills the canvas. */
    frame->width = 640;
    frame->height = 512;
    frame->line_repeat = 1;
    frame->teletext = 1;
    memset(frame->pixels, 5, sizeof(frame->pixels));
    bbc_canvas_frame(canvas, frame);
    CHECK(AT(canvas, 0, 0) == 5 && AT(canvas, 639, 511) == 5);
    /* The rows under the picture are left for the status bar. */
    CHECK(AT(canvas, 0, 512) == 0 && AT(canvas, 639, 531) == 0);

    /* Too tall with repeat 2: cut, not overrun. */
    frame->height = 400;
    frame->line_repeat = 2;
    bbc_canvas_frame(canvas, frame);
    CHECK(AT(canvas, 0, 0) == 5 && AT(canvas, 639, 511) == 5);
    free(frame);
}

static int block_glyph(void *context, char c, unsigned x, unsigned y)
{
    (void)context;
    (void)x;
    (void)y;
    return c != ' ';
}

/* The bar takes the bottom rows and nothing above them, and draws in palette
 * indices: the BBC colours for the lamps, the menu inks for the legends. */
static void test_statusbar(void)
{
    static uint8_t canvas[BBC_CANVAS_WIDTH * BBC_CANVAS_HEIGHT];
    bbc_fps_surface_t s = {canvas, BBC_CANVAS_WIDTH, 1u, BBC_CANVAS_WIDTH,
                           BBC_CANVAS_HEIGHT};
    bbc_fps_style_t style = {0, 0, 0, BBC_CANVAS_GLYPH_WIDTH,
                             BBC_CANVAS_GLYPH_HEIGHT, 1, block_glyph, NULL};
    bbc_statusbar_layout_t bar;
    bbc_statusbar_inks_t inks;
    bbc_status_items_t items;
    uint32_t palette[BBC_CANVAS_COLOURS];
    unsigned green = 0;
    unsigned legend = 0;

    bbc_canvas_statusbar_place(&bar);
    bbc_canvas_statusbar_inks(&inks);
    bbc_canvas_palette(palette);
    CHECK(bar.y == 512 && bar.h == 20 && bar.w == 640 && bar.scale == 1);
    CHECK(bbc_statusbar_cells(&bar, &style) == 80);
    CHECK(palette[inks.led[BBC_LED_GREEN]] == bbc_video_rgb(2));
    CHECK(palette[inks.led[BBC_LED_RED]] == bbc_video_rgb(1));
    CHECK(palette[inks.led[BBC_LED_AMBER]] == bbc_video_rgb(3));
    CHECK(palette[inks.text] == 0xFFFFFFu && palette[inks.paper] == 0u);

    memset(canvas, 5, sizeof(canvas));
    memset(&items, 0, sizeof items);
    items.count = 1;
    items.item[0].kind = BBC_ITEM_LED;
    items.item[0].led = BBC_LED_GREEN;
    items.item[0].x = 1;
    items.item[0].w = 6;
    strcpy(items.item[0].text, "PWR");
    bbc_statusbar_paint(&s, &style, &inks, &items, NULL, &bar);
    CHECK(AT(canvas, 0, 511) == 5 && AT(canvas, 639, 511) == 5);
    CHECK(AT(canvas, 0, 512) == BBC_CANVAS_PAPER(0));
    CHECK(AT(canvas, 639, 531) == BBC_CANVAS_PAPER(0));
    for (unsigned y = 512; y < 532; y++)
    {
        for (unsigned x = 0; x < 640; x++)
        {
            green += AT(canvas, x, y) == inks.led[BBC_LED_GREEN];
            legend += AT(canvas, x, y) == inks.text;
        }
    }
    CHECK(green == 12 * 8 - 4);
    CHECK(legend == 3 * 8 * 16);
}

static void test_palette(void)
{
    uint32_t p[BBC_CANVAS_COLOURS];

    bbc_canvas_palette(p);
    CHECK(p[0] == bbc_video_rgb(0) && p[7] == bbc_video_rgb(7));
    CHECK(p[BBC_CANVAS_INK(BBC_MENU_CELL_TEXT)] == 0xFFFFFFu);
    CHECK(p[BBC_CANVAS_PAPER(BBC_MENU_CELL_TEXT)] == 0x000000u);
    CHECK(p[BBC_CANVAS_PAPER(BBC_MENU_CELL_TITLE)] == 0xE0E0E0u);
    CHECK(p[BBC_CANVAS_PAPER(BBC_MENU_CELL_SELECTED)] == 0x2040A0u);
    CHECK(p[BBC_CANVAS_INK(BBC_MENU_CELL_DIM)] == 0xA0A8B8u);
}

/* A glyph with ink only on its top row, and none for a space. */
static int fake_glyph(void *context, char c, unsigned x, unsigned y)
{
    (*(int *)context)++;
    return c != ' ' && y == 0 && x < 8;
}

static void test_menu(void)
{
    static uint8_t canvas[BBC_CANVAS_WIDTH * BBC_CANVAS_HEIGHT];
    static bbc_menu_t menu;
    int calls = 0;
    unsigned b = BBC_CANVAS_MENU_BORDER;
    unsigned x0 = (BBC_CANVAS_WIDTH - (BBC_MENU_COLS * 8 + 2 * b)) / 2;
    unsigned y0 = (BBC_CANVAS_HEIGHT - (BBC_MENU_ROWS * 16 + 2 * b)) / 2;
    unsigned cx = x0 + b;
    unsigned cy = y0 + b;

    memset(menu.text, ' ', sizeof(menu.text));
    for (int r = 0; r < BBC_MENU_ROWS; r++) {
        menu.text[r][BBC_MENU_COLS] = '\0';
    }
    memset(menu.cell, BBC_MENU_CELL_TEXT, sizeof(menu.cell));
    menu.text[0][0] = 'M';
    menu.cell[0][0] = BBC_MENU_CELL_TITLE;
    menu.text[2][1] = 'x';
    menu.cell[2][1] = BBC_MENU_CELL_SELECTED;
    menu.cell[2][2] = BBC_MENU_CELL_DIM;
    bbc_canvas_menu(canvas, &menu, fake_glyph, &calls);
    CHECK(calls == BBC_MENU_COLS * BBC_MENU_ROWS * 128);
    /* The panel fills the canvas; any border is paper too. */
    CHECK(AT(canvas, x0, y0) == (b == 0 ? BBC_CANVAS_INK(BBC_MENU_CELL_TITLE)
                                        : BBC_CANVAS_PAPER(BBC_MENU_CELL_TEXT)));
    CHECK(x0 + BBC_MENU_COLS * 8 + 2 * b <= BBC_CANVAS_WIDTH);
    /* The first cell: title ink on its top row, paper below. */
    CHECK(AT(canvas, cx, cy) == BBC_CANVAS_INK(BBC_MENU_CELL_TITLE));
    CHECK(AT(canvas, cx + 7, cy) == BBC_CANVAS_INK(BBC_MENU_CELL_TITLE));
    CHECK(AT(canvas, cx, cy + 1) == BBC_CANVAS_PAPER(BBC_MENU_CELL_TITLE));
    CHECK(AT(canvas, cx + 8, cy) == BBC_CANVAS_PAPER(BBC_MENU_CELL_TEXT));
    /* Row 2, column 1 is selected; its neighbour is a dim space. */
    CHECK(AT(canvas, cx + 8, cy + 32) ==
          BBC_CANVAS_INK(BBC_MENU_CELL_SELECTED));
    CHECK(AT(canvas, cx + 16, cy + 32) ==
          BBC_CANVAS_PAPER(BBC_MENU_CELL_DIM));
    CHECK(AT(canvas, cx + BBC_MENU_COLS * 8 - 1, cy + BBC_MENU_ROWS * 16 - 1) == BBC_CANVAS_PAPER(0));

    /* The menu's own glyphs are drawn without asking the font. */
    menu.text[3][0] = BBC_GLYPH_TICK;
    menu.cell[3][0] = BBC_MENU_CELL_ON;
    calls = 0;
    bbc_canvas_menu(canvas, &menu, fake_glyph, &calls);
    CHECK(calls == (BBC_MENU_COLS * BBC_MENU_ROWS - 1) * 128);
    CHECK(AT(canvas, cx, cy + 48) == BBC_CANVAS_PAPER(0));
    CHECK(AT(canvas, cx, cy + 48 + 4) == BBC_CANVAS_PAPER(0));
    CHECK(AT(canvas, cx + 7, cy + 48 + 4) ==
          BBC_CANVAS_INK(BBC_MENU_CELL_ON));
}

int main(void)
{
    test_frame();
    test_palette();
    test_statusbar();
    test_menu();
    if (failures != 0) {
        printf("canvas: %d failures\n", failures);
        return 1;
    }
    printf("canvas: all tests passed\n");
    return 0;
}
