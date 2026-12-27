#ifndef BBC_CANVAS_H
#define BBC_CANVAS_H

/* The remote display's screen: a 640 x 512 canvas of palette indices.
 * Indices 0 to 7 are the BBC colours and 8 to 15 the menu's ink and paper
 * for each cell attribute. */

#include <stdint.h>

#include "bbc_menu.h"
#include "bbc_statusbar.h"
#include "bbc_video.h"

#define BBC_CANVAS_WIDTH 640
#define BBC_CANVAS_PICTURE_HEIGHT 512
#define BBC_CANVAS_BAR_HEIGHT (BBC_CANVAS_GLYPH_HEIGHT + 4)
#define BBC_CANVAS_HEIGHT (BBC_CANVAS_PICTURE_HEIGHT + BBC_CANVAS_BAR_HEIGHT)
#define BBC_CANVAS_COLOURS 16

/* A menu cell attribute is ink in bits 0-2 and paper in bits 3-4. The inks
 * and papers are palette entries 8 to 12 and 13 to 15; entries 0 to 7 belong
 * to the machine. Menu colours as 0xRRGGBB, indexed by ink and paper. */
#define BBC_CANVAS_MENU_INK_RGB \
    {0xFFFFFFu, 0xA0A8B8u, 0x40E060u, 0xF05050u, 0x000000u}
#define BBC_CANVAS_MENU_PAPER_RGB \
    {0x000000u, 0x2040A0u, 0xE0E0E0u}

/* Palette index of a cell attribute's ink and paper. */
#define BBC_CANVAS_INK(cell) (8 + ((cell) & 7))
#define BBC_CANVAS_PAPER(cell) (13 + (((cell) >> 3) & 3))

/* Glyph codes the menu draws itself. */
#define BBC_GLYPH_TICK '\x01'
#define BBC_GLYPH_BOX '\x02'
#define BBC_GLYPH_ARROW '\x03'
#define BBC_GLYPH_UP '\x04'
#define BBC_GLYPH_DOWN '\x05'
#define BBC_GLYPH_HLINE '\x06'
#define BBC_GLYPH_VLINE '\x07'
#define BBC_GLYPH_TL '\x08'
#define BBC_GLYPH_TR '\x0B'
#define BBC_GLYPH_BL '\x0C'
#define BBC_GLYPH_BR '\x0D'
#define BBC_GLYPH_LAST '\x0D'

#define BBC_CANVAS_GLYPH_WIDTH 8
#define BBC_CANVAS_GLYPH_HEIGHT 16
#define BBC_CANVAS_MENU_BORDER 0

/* Draw the rendered field centred on black. A bitmap mode line is shown
 * twice; a field larger than the canvas is cut. */
void bbc_canvas_frame(uint8_t *canvas, const bbc_frame_t *frame);

/* The 16 colours as 0xRRGGBB. */
void bbc_canvas_palette(uint32_t palette[BBC_CANVAS_COLOURS]);

/* Whether pixel (x, y) of the 8 x 16 cell for character c is ink. */
typedef int (*bbc_canvas_glyph_fn)(void *context, char c, unsigned x,
                                   unsigned y);

/* The same for a menu character: the menu's own glyph codes are drawn here
 * and the rest come from glyph. */
int bbc_canvas_menu_glyph(bbc_canvas_glyph_fn glyph, void *context, char c,
                          unsigned x, unsigned y);

/* The status bar's place on the canvas and its colours, for
 * bbc_statusbar_paint() on the canvas as a one byte a pixel surface. The
 * bar has the BBC_CANVAS_BAR_HEIGHT rows under the picture's
 * BBC_CANVAS_PICTURE_HEIGHT, so it never covers the picture. The lamps use
 * the BBC colours red, green and yellow. */
void bbc_canvas_statusbar_place(bbc_statusbar_layout_t *bar);
void bbc_canvas_statusbar_inks(bbc_statusbar_inks_t *inks);

/* Draw the rendered menu text (menu->text and menu->cell) centred on
 * black, in a panel with a border. */
void bbc_canvas_menu(uint8_t *canvas, const bbc_menu_t *menu,
                     bbc_canvas_glyph_fn glyph, void *context);

/* The same for any text and cell grid of the menu's size. */
void bbc_canvas_panel(uint8_t *canvas,
                      const char text[BBC_MENU_ROWS][BBC_MENU_COLS + 1],
                      const uint8_t cell[BBC_MENU_ROWS][BBC_MENU_COLS],
                      bbc_canvas_glyph_fn glyph, void *context);

#endif
