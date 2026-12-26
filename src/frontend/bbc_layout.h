#ifndef BBC_LAYOUT_H
#define BBC_LAYOUT_H
/* Where the picture, the status bar and the overlays go on a screen.
 *
 * The picture and the bar are placed first (bbc_scale, bbc_statusbar). The
 * frame rate counter and the notice line then take room in the margins round
 * the picture. Only when a screen has no margin that fits does an overlay
 * fall back onto the picture; nothing is shrunk to make room. The remote
 * display's 640 x 512 canvas has no margins, so it always falls back.
 *
 * Overlay rectangles are slots: they include the margin the drawing code
 * leaves round its panel, so a drawing routine is given the slot's anchor
 * (counter: right and top edges; notice: left, right and bottom edges). */
#include "bbc_fps.h"
#include "bbc_scale.h"
#include "bbc_statusbar.h"

typedef struct
{
    /* The whole screen. A later bezel is drawn here, round the picture. */
    bbc_fps_rect_t surround;
    bbc_fps_rect_t picture;
    bbc_fps_rect_t bar;     /* h is 0 when there is no bar */
    bbc_fps_rect_t counter; /* h is 0 when it does not fit anywhere */
    bbc_fps_rect_t notice;  /* h is 0 when it does not fit anywhere */
    unsigned counter_over_picture;
    unsigned notice_over_picture;
} bbc_layout_t;

/* Lay out a dst_w x dst_h screen. plan is the picture as placed (after
 * bbc_statusbar_layout() moved it); bar is that layout or NULL. counter_w,
 * counter_h and notice_h are the slot sizes in pixels; counter_h or
 * notice_h 0 leaves that overlay out. */
void bbc_layout_make(unsigned dst_w, unsigned dst_h,
                     const bbc_scale_plan_t *plan,
                     const bbc_statusbar_layout_t *bar, unsigned counter_w,
                     unsigned counter_h, unsigned notice_h,
                     bbc_layout_t *out);

/* Slot sizes for text drawn in cells of cell_w x cell_h at the given scale:
 * the panel (text plus a 2 pixel border each side) and the margin the
 * drawing leaves. A counter slot holds chars characters. */
void bbc_layout_counter_slot(unsigned chars, unsigned cell_w, unsigned cell_h,
                             unsigned scale, unsigned *w, unsigned *h);
unsigned bbc_layout_notice_slot(unsigned cell_h, unsigned scale);

/* Whether two rectangles share a pixel; an empty one shares none. */
int bbc_layout_meets(const bbc_fps_rect_t *a, const bbc_fps_rect_t *b);

#endif
