#ifndef BBC_CANVAS_H
#define BBC_CANVAS_H

/* The remote display's screen: a 640 x 512 canvas of palette indices.
 * Indices 0 to 7 are the BBC colours and 8 to 15 the menu's ink and paper
 * for each cell attribute. */

#include <stdint.h>

#include "bbc_menu.h"
#include "bbc_video.h"

#define BBC_CANVAS_WIDTH 640
#define BBC_CANVAS_HEIGHT 512
#define BBC_CANVAS_COLOURS 16

/* Menu colours as 0xRRGGBB, indexed by bbc_menu_cell_t. */
#define BBC_CANVAS_MENU_INK_RGB \
    {0xFFFFFFu, 0x000000u, 0x000000u, 0xA8B0C0u}
#define BBC_CANVAS_MENU_PAPER_RGB \
    {0x102050u, 0x30B0D0u, 0xF0D040u, 0x102050u}

/* Palette index of a cell attribute's ink and paper. */
#define BBC_CANVAS_INK(cell) (8 + ((cell) & 3))
#define BBC_CANVAS_PAPER(cell) (12 + ((cell) & 3))

#define BBC_CANVAS_GLYPH_WIDTH 8
#define BBC_CANVAS_GLYPH_HEIGHT 16
#define BBC_CANVAS_MENU_BORDER 8

/* Draw the rendered field centred on black. A bitmap mode line is shown
 * twice; a field larger than the canvas is cut. */
void bbc_canvas_frame(uint8_t *canvas, const bbc_frame_t *frame);

/* The 16 colours as 0xRRGGBB. */
void bbc_canvas_palette(uint32_t palette[BBC_CANVAS_COLOURS]);

/* Whether pixel (x, y) of the 8 x 16 cell for character c is ink. */
typedef int (*bbc_canvas_glyph_fn)(void *context, char c, unsigned x,
                                   unsigned y);

/* Draw the rendered menu text (menu->text and menu->cell) centred on
 * black, in a panel with a border. */
void bbc_canvas_menu(uint8_t *canvas, const bbc_menu_t *menu,
                     bbc_canvas_glyph_fn glyph, void *context);

#endif
