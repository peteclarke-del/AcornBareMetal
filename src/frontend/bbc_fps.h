#ifndef BBC_FPS_H
#define BBC_FPS_H

/* The frame rate counter: a small readout over the top right of the picture,
 * for the HDMI screen and the remote display. It is drawn on the output
 * after the machine's field has been rendered, so the machine never sees
 * it.
 *
 * The live loop reports each field: whether it reached the screen and
 * whether it was late. Once a second the counter turns the fields counted in
 * that second into a reading such as "50.0", and shows it red if any field
 * in that second was late. */

#include <stddef.h>
#include <stdint.h>

#define BBC_FPS_WINDOW_US 1000000u
#define BBC_FPS_FIELDS_PER_SECOND 50u
#define BBC_FPS_TEXT_MAX 24

typedef struct
{
    int started;
    uint64_t start_us;
    unsigned presented;
    unsigned ran;
    int late;
    /* The last reading, such as "SPD 100%  50.0 fps"; empty until the
     * first second is over. */
    char text[BBC_FPS_TEXT_MAX];
    /* An optional second line under the reading, set by the caller each
     * time a reading closes; empty for a single line. */
    char text2[BBC_FPS_TEXT_MAX];
    int red;
} bbc_fps_t;

/* Forget the reading and start counting again at the next field, as when
 * the counter is switched off or the machine was paused. */
void bbc_fps_reset(bbc_fps_t *fps);

/* Count one field at time now_us. ran is how many emulated fields the
 * machine ran for it (1 normally, more while fast forwarding, 0 if held);
 * presented is 1 if it was copied to the screen; late is 1 if it was late
 * (see docs/architecture.md). The first field after a reset only starts the
 * clock. Returns 1 when this field closed a second and the reading changed:
 * the speed as a percentage of the real machine and the frames presented. */
int bbc_fps_field(bbc_fps_t *fps, uint64_t now_us, int ran, int presented,
                  int late);

/* The lines and the widest line, in characters, that the panel will show. */
unsigned bbc_fps_lines(const bbc_fps_t *fps);
unsigned bbc_fps_chars(const bbc_fps_t *fps);

/* Whether pixel (x, y) of the cell for character c is ink. */
typedef int (*bbc_fps_glyph_fn)(void *context, char c, unsigned x,
                                unsigned y);

/* The pixels to draw into: base points at the top left, bytes is 1, 2 or 4
 * per pixel. */
typedef struct
{
    uint8_t *base;
    unsigned pitch;
    unsigned bytes;
    unsigned width;
    unsigned height;
} bbc_fps_surface_t;

/* Colours already packed in the surface's pixel format. */
typedef struct
{
    uint32_t ink;
    uint32_t ink_late;
    uint32_t paper;
    unsigned cell_w;
    unsigned cell_h;
    unsigned scale;
    bbc_fps_glyph_fn glyph;
    void *context;
} bbc_fps_style_t;

typedef struct
{
    unsigned x, y, w, h;
} bbc_fps_rect_t;

/* The area bbc_fps_draw() covers with the same arguments. Returns 0, and
 * leaves rect alone, if nothing would be drawn. A presenter can keep the
 * picture out of this area so the panel never flickers. */
int bbc_fps_panel(const bbc_fps_surface_t *surface,
                  const bbc_fps_style_t *style, const bbc_fps_t *fps,
                  unsigned right, unsigned top, bbc_fps_rect_t *rect);

/* Draw the reading on a panel whose top right corner is just inside
 * (right, top), the picture's top right. Does nothing before the first
 * reading. Clipped to the surface. */
void bbc_fps_draw(const bbc_fps_surface_t *surface,
                  const bbc_fps_style_t *style, const bbc_fps_t *fps,
                  unsigned right, unsigned top);

#endif
