#ifndef BBC_STATUSBAR_H
#define BBC_STATUSBAR_H

/* Where the status bar goes on the HDMI screen. The bar is one row of
 * glyphs along the bottom edge, below the picture. If the picture does not
 * leave room, it moves up as far as it can; whatever still reaches into the
 * bar is reported so the bar can be drawn over it. */

#include "bbc_fps.h"
#include "bbc_scale.h"
#include "bbc_status.h"

#define BBC_STATUSBAR_GLYPH_W 8u
#define BBC_STATUSBAR_GLYPH_H 16u
/* Screens at least this wide get a double size bar. */
#define BBC_STATUSBAR_WIDE 1440u
/* Widest screen the bar is drawn on. */
#define BBC_STATUSBAR_MAX_WIDTH 4096u

/* The "Status bar" setting. Activity shows the bar while a drive, the tape
 * or the card is busy and for a short while after. */
typedef enum
{
    BBC_STATUSBAR_OFF = 0,
    BBC_STATUSBAR_ON,
    BBC_STATUSBAR_ACTIVITY,
    BBC_STATUSBAR_COUNT
} bbc_statusbar_mode_t;

typedef struct
{
    unsigned x, y, w, h;
    unsigned scale;   /* output pixels per glyph pixel */
    unsigned overlap; /* rows of the picture the bar covers, 0 if none */
} bbc_statusbar_layout_t;

unsigned bbc_statusbar_scale(unsigned dst_w);

/* Place the bar for the screen and the picture plan. The plan's y0 is moved
 * up when that makes room. Returns 0 and leaves everything alone for an
 * empty screen or one wider than BBC_STATUSBAR_MAX_WIDTH. */
int bbc_statusbar_layout(unsigned dst_w, unsigned dst_h,
                         bbc_scale_plan_t *plan, bbc_statusbar_layout_t *out);

/* The menu ink (0 to 4, as in bbc_canvas.h) that colours a cell attribute,
 * so the HDMI screen and the remote display agree. */
unsigned bbc_statusbar_ink(uint8_t attr);

/* Colours already packed in the surface's pixel format. */
typedef struct
{
    uint32_t paper;
    uint32_t ink[BBC_STATUS_ATTR_COUNT];
} bbc_statusbar_colours_t;

/* Draw the cells into the bar's rectangle, the 80 columns centred and the
 * rest of the row in paper. style supplies the glyph callback and the cell
 * size; its colours are not used. A cell column that would pass the bar's
 * edge is cut. */
void bbc_statusbar_draw(const bbc_fps_surface_t *surface,
                        const bbc_fps_style_t *style,
                        const bbc_statusbar_colours_t *colours,
                        const bbc_status_cells_t *cells,
                        const bbc_statusbar_layout_t *bar);

/* Colours for the item drawer, already packed in the surface's pixel
 * format. led[] holds the lit colour of each lamp; BBC_LED_OFF is unused,
 * an unlit lamp is an outline in dim. */
typedef struct
{
    uint32_t paper;
    uint32_t text;
    uint32_t dim;
    uint32_t warn;
    uint32_t led[BBC_LED_COUNT];
} bbc_statusbar_inks_t;

/* How many font cells the bar is wide. */
unsigned bbc_statusbar_cells(const bbc_statusbar_layout_t *bar,
                             const bbc_fps_style_t *style);

/* Draw the items into the bar's rectangle: lamps as rounded blocks, a stick
 * as a cross of squares and a fire button, legends from style's glyphs. A
 * font cell is style->cell_w by cell_h glyph pixels, each bar->scale
 * pixels square, and the bar is taller than a cell by two glyph pixels
 * above and below. drawn is what the bar shows now, or NULL when it holds
 * something else: only the items that differ are repainted. */
void bbc_statusbar_paint(const bbc_fps_surface_t *surface,
                         const bbc_fps_style_t *style,
                         const bbc_statusbar_inks_t *inks,
                         const bbc_status_items_t *items,
                         const bbc_status_items_t *drawn,
                         const bbc_statusbar_layout_t *bar);

#endif
