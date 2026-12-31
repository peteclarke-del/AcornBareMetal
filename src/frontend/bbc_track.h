#ifndef BBC_TRACK_H
#define BBC_TRACK_H

/* What each of the display's pages last held.
 *
 * With two pages the presenter draws a field into the page that is not being
 * shown, so a row that did not change this field may still be out of date in
 * that page: it changed while the other page was the one drawn into. Each
 * page therefore keeps its own record. A picture row is redrawn when it
 * changed since the page's own serial, all rows when the page was never
 * drawn or invalidated. Overlays (menu, panel, status bar, log pane,
 * counter) carry a generation counter; a page redraws an overlay whose
 * generation it has not yet drawn, so a change reaches both pages over two
 * swaps. */

#include <stdint.h>

typedef enum
{
    BBC_OVERLAY_MENU = 0,
    BBC_OVERLAY_PANEL,
    BBC_OVERLAY_BAR,
    BBC_OVERLAY_LOG,
    BBC_OVERLAY_COUNTER,
    BBC_OVERLAY_COUNT
} bbc_overlay_t;

typedef struct
{
    uint32_t gen[BBC_OVERLAY_COUNT];
} bbc_overlays_t;

typedef struct
{
    uint32_t seen;
    int valid;
    uint32_t applied[BBC_OVERLAY_COUNT];
} bbc_track_t;

void bbc_overlays_init(bbc_overlays_t *o);
/* Note that overlay kind changed: every page redraws it. */
void bbc_overlays_bump(bbc_overlays_t *o, bbc_overlay_t kind);

void bbc_track_init(bbc_track_t *t);
/* Forget everything the page holds, as after a mode change or a clear. */
void bbc_track_invalidate(bbc_track_t *t);

/* The page was cleared: it holds no overlay. */
void bbc_track_forget_overlays(bbc_track_t *t);

/* How to bring the page up to date. Returns nonzero when every picture row
 * must be redrawn, as for a page never drawn or invalidated; otherwise *seen
 * is the serial to ask bbc_frame_row_changed_since with. A change of layout
 * is the caller's to see: it invalidates the page. */
int bbc_track_plan(const bbc_track_t *t, uint32_t *seen);
/* The page now shows the frame of serial. */
void bbc_track_done(bbc_track_t *t, uint32_t serial);

/* Whether the page lacks the current state of overlay kind. */
int bbc_track_overlay_stale(const bbc_track_t *t, const bbc_overlays_t *o,
                            bbc_overlay_t kind);
void bbc_track_overlay_done(bbc_track_t *t, const bbc_overlays_t *o,
                            bbc_overlay_t kind);

#endif
