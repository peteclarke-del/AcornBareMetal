#ifndef BBC_STATUSBAR_H
#define BBC_STATUSBAR_H

/* Where the status bar goes on the HDMI screen. The bar is one row of
 * glyphs along the bottom edge, below the picture. If the picture does not
 * leave room, it moves up as far as it can; whatever still reaches into the
 * bar is reported so the bar can be drawn over it. */

#include "bbc_scale.h"

#define BBC_STATUSBAR_GLYPH_W 8u
#define BBC_STATUSBAR_GLYPH_H 16u
/* Screens at least this wide get a double size bar. */
#define BBC_STATUSBAR_WIDE 1440u

/* The "Status bar" setting. Activity shows the bar while a drive, the tape
 * or the card is busy and for a short while after. */
typedef enum
{
    BBC_STATUSBAR_OFF = 0,
    BBC_STATUSBAR_ON,
    BBC_STATUSBAR_ACTIVITY,
    BBC_STATUSBAR_COUNT
} bbc_statusbar_mode_t;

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
 * empty screen. */
int bbc_statusbar_layout(unsigned dst_w, unsigned dst_h,
                         bbc_scale_plan_t *plan, bbc_statusbar_layout_t *out);

#endif
