#include "bbc_canvas.h"

#include "bbc_statusbar.h"

#include <string.h>

void bbc_canvas_frame(uint8_t *canvas, const bbc_frame_t *frame)
{
    unsigned repeat = frame->line_repeat != 0u ? frame->line_repeat : 1u;
    unsigned width = frame->width;
    unsigned lines = (unsigned)frame->height * repeat;
    unsigned x0;
    unsigned y0;

    memset(canvas, 0, (size_t)BBC_CANVAS_WIDTH * BBC_CANVAS_HEIGHT);
    if (width > BBC_CANVAS_WIDTH)
    {
        width = BBC_CANVAS_WIDTH;
    }
    if (lines > BBC_CANVAS_HEIGHT)
    {
        lines = BBC_CANVAS_HEIGHT;
    }
    x0 = (BBC_CANVAS_WIDTH - width) / 2u;
    y0 = (BBC_CANVAS_HEIGHT - lines) / 2u;
    for (unsigned y = 0; y < lines; y++)
    {
        const uint8_t *src = &frame->pixels[(y / repeat) * frame->width];

        memcpy(&canvas[(size_t)(y0 + y) * BBC_CANVAS_WIDTH + x0], src, width);
    }
}

void bbc_canvas_palette(uint32_t palette[BBC_CANVAS_COLOURS])
{
    static const uint32_t ink[5] = BBC_CANVAS_MENU_INK_RGB;
    static const uint32_t paper[3] = BBC_CANVAS_MENU_PAPER_RGB;

    for (uint8_t c = 0; c < 8u; c++)
    {
        palette[c] = bbc_video_rgb(c);
    }
    for (int i = 0; i < 5; i++)
    {
        palette[BBC_CANVAS_INK(i)] = ink[i];
    }
    for (int i = 0; i < 3; i++)
    {
        palette[BBC_CANVAS_PAPER(i << 3)] = paper[i];
    }
}

/* Rows of the glyphs the menu draws itself, top row first, leftmost pixel
 * in bit 7. */
static const uint8_t k_glyphs[13][BBC_CANVAS_GLYPH_HEIGHT] = {
    {0, 0, 0, 0, 0x01, 0x03, 0x86, 0xCC, 0x78, 0x30, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0x7E, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x7E, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0x08, 0x0C, 0xFE, 0xFE, 0x0C, 0x08, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0x10, 0x38, 0x7C, 0xFE, 0, 0, 0, 0, 0, 0, 0},
    {0, 0, 0, 0, 0, 0xFE, 0x7C, 0x38, 0x10, 0, 0, 0, 0, 0, 0, 0},
    /* Box lines: horizontal, vertical, then the corners; codes 9 and 10 are
     * unused. */
    {0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0},
    {0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18,
     0x18, 0x18, 0x18, 0x18},
    {0, 0, 0, 0, 0, 0, 0, 0x1F, 0x1F, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18},
    {0}, {0},
    {0, 0, 0, 0, 0, 0, 0, 0xF8, 0xF8, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18},
    {0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x1F, 0x1F, 0, 0, 0, 0, 0, 0, 0},
    {0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0xF8, 0xF8, 0, 0, 0, 0, 0, 0, 0}};

int bbc_canvas_menu_glyph(bbc_canvas_glyph_fn glyph, void *context, char c,
                          unsigned x, unsigned y)
{
    if (c >= BBC_GLYPH_TICK && c <= BBC_GLYPH_LAST)
    {
        return (k_glyphs[c - BBC_GLYPH_TICK][y] & (0x80u >> x)) != 0u;
    }
    return glyph(context, c, x, y);
}

void bbc_canvas_menu(uint8_t *canvas, const bbc_menu_t *menu,
                     bbc_canvas_glyph_fn glyph, void *context)
{
    bbc_canvas_panel(canvas, menu->text, menu->cell, glyph, context);
}

void bbc_canvas_panel(uint8_t *canvas,
                      const char text[BBC_MENU_ROWS][BBC_MENU_COLS + 1],
                      const uint8_t cells[BBC_MENU_ROWS][BBC_MENU_COLS],
                      bbc_canvas_glyph_fn glyph, void *context)
{
    enum
    {
        CW = BBC_CANVAS_GLYPH_WIDTH,
        CH = BBC_CANVAS_GLYPH_HEIGHT,
        B = BBC_CANVAS_MENU_BORDER,
        PANEL_W = BBC_MENU_COLS * CW + 2 * B,
        PANEL_H = BBC_MENU_ROWS * CH + 2 * B
    };
    _Static_assert(PANEL_W <= BBC_CANVAS_WIDTH && PANEL_H <= BBC_CANVAS_HEIGHT,
                   "the menu must fit the remote canvas");
    unsigned x0 = (BBC_CANVAS_WIDTH - PANEL_W) / 2u;
    unsigned y0 = (BBC_CANVAS_HEIGHT - PANEL_H) / 2u;

    memset(canvas, 0, (size_t)BBC_CANVAS_WIDTH * BBC_CANVAS_HEIGHT);
    for (unsigned y = 0; y < PANEL_H; y++)
    {
        memset(&canvas[(size_t)(y0 + y) * BBC_CANVAS_WIDTH + x0],
               BBC_CANVAS_PAPER(BBC_MENU_CELL_TEXT), PANEL_W);
    }
    for (int row = 0; row < BBC_MENU_ROWS; row++)
    {
        for (int col = 0; col < BBC_MENU_COLS; col++)
        {
            unsigned cell = cells[row][col] & 0x1Fu;
            char c = text[row][col];
            unsigned left = x0 + B + (unsigned)col * CW;
            unsigned top = y0 + B + (unsigned)row * CH;

            for (unsigned y = 0; y < CH; y++)
            {
                uint8_t *out = &canvas[(size_t)(top + y) * BBC_CANVAS_WIDTH +
                                       left];

                for (unsigned x = 0; x < CW; x++)
                {
                    out[x] = (uint8_t)(bbc_canvas_menu_glyph(glyph, context, c, x, y)
                                           ? BBC_CANVAS_INK(cell)
                                           : BBC_CANVAS_PAPER(cell));
                }
            }
        }
    }
}

void bbc_canvas_statusbar(uint8_t *canvas, const bbc_status_cells_t *cells,
                          bbc_canvas_glyph_fn glyph, void *context)
{
    uint8_t *top = canvas + (size_t)(BBC_CANVAS_HEIGHT -
                                     BBC_CANVAS_GLYPH_HEIGHT) *
                                BBC_CANVAS_WIDTH;
    uint8_t paper = (uint8_t)BBC_CANVAS_PAPER(BBC_MENU_CELL_TEXT);

    for (unsigned y = 0; y < BBC_CANVAS_GLYPH_HEIGHT; y++)
    {
        uint8_t *row = top + (size_t)y * BBC_CANVAS_WIDTH;

        for (unsigned col = 0; col < BBC_STATUS_COLS; col++)
        {
            uint8_t ink = (uint8_t)BBC_CANVAS_INK(
                bbc_statusbar_ink(cells->attr[col]));

            for (unsigned x = 0; x < BBC_CANVAS_GLYPH_WIDTH; x++)
            {
                row[col * BBC_CANVAS_GLYPH_WIDTH + x] =
                    glyph(context, cells->ch[col], x, y) ? ink : paper;
            }
        }
    }
}
