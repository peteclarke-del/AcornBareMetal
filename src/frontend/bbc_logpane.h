#ifndef BBC_LOGPANE_H
#define BBC_LOGPANE_H
/* The log column: the most recent notice lines, kept for the presenter to
 * draw in the left margin beside the picture.
 *
 * Text goes in as a byte stream (put). A line ends at LF; CR and other
 * control characters are dropped, and a line longer than BBC_LOGPANE_LINE_MAX
 * is cut. The ring keeps the last BBC_LOGPANE_LINES lines. Wrapping to a
 * width is done when the lines are read (view), so the pane follows a
 * margin that changes with the picture. Nothing here allocates or draws. */
#include <stddef.h>

#include "bbc_layout.h"

#define BBC_LOGPANE_LINES 32u
#define BBC_LOGPANE_LINE_MAX 120u
#define BBC_LOGPANE_COLS_MAX 64u
#define BBC_LOGPANE_ROWS_MAX 64u
/* Blank pixels round the text inside the area. */
#define BBC_LOGPANE_PAD 4u
/* A redraw is at most this often, in calls to bbc_logpane_take_due, and
 * paints at most BBC_LOGPANE_BAND_ROWS scanlines a call, so a chatty source
 * never puts the whole column in one field. */
#define BBC_LOGPANE_MIN_FIELDS 10u
#define BBC_LOGPANE_BAND_ROWS 48u
/* Narrower than this and the pane is not drawn. */
#define BBC_LOGPANE_COLS_MIN 8u

typedef struct
{
    char line[BBC_LOGPANE_LINES][BBC_LOGPANE_LINE_MAX];
    unsigned char len[BBC_LOGPANE_LINES];
    unsigned head;  /* where the next line goes */
    unsigned count; /* lines held */
    char cur[BBC_LOGPANE_LINE_MAX];
    unsigned cur_len;
    int changed;
    unsigned since; /* calls to take_due since the last redraw began */
} bbc_logpane_t;

typedef char bbc_logpane_row_t[BBC_LOGPANE_COLS_MAX + 1u];

void bbc_logpane_init(bbc_logpane_t *p);

/* Add text. A line is complete at its LF; the rest waits for more. */
void bbc_logpane_put(bbc_logpane_t *p, const char *text, size_t len);

/* Whether a line was added since the last call; clears the flag. */
int bbc_logpane_take_changed(bbc_logpane_t *p);

/* Call once per field. 1 when a redraw should begin: a line was added and
 * at least BBC_LOGPANE_MIN_FIELDS calls have passed since the last one
 * began. The flag stays set until then. */
int bbc_logpane_take_due(bbc_logpane_t *p);

/* Mark the pane changed, so the next draw repaints it. */
void bbc_logpane_touch(bbc_logpane_t *p);

/* The newest lines that fit rows rows of cols characters, wrapped at a
 * space where there is one, oldest first. Returns the rows filled: the
 * newest line ends the last, and the oldest rows drop off the top when the
 * lines do not fit. cols is 1 to BBC_LOGPANE_COLS_MAX, rows at most
 * BBC_LOGPANE_ROWS_MAX. */
unsigned bbc_logpane_view(const bbc_logpane_t *p, unsigned cols,
                          unsigned rows, bbc_logpane_row_t *out);

/* Where the pane goes in a layout and how many cells it holds: the left
 * margin, above the bar, below the counter if that is in it. Returns 0 and
 * leaves the rectangle empty when the margin holds fewer than
 * BBC_LOGPANE_COLS_MIN cells. */
int bbc_logpane_fit(const bbc_layout_t *layout, unsigned cell_w,
                    unsigned cell_h, bbc_fps_rect_t *area, unsigned *cols,
                    unsigned *rows);

#endif
