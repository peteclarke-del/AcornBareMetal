#ifndef BBC_VIDEO_H
#define BBC_VIDEO_H

#include <stddef.h>
#include <stdint.h>

#include "bbc_vidlog.h"

/* Largest field the renderer produces: 640 pixels across the 40 us
 * displayed line, and up to 512 lines: bitmap scan lines, or 25 rows of 20
 * teletext lines (MODE 7, both interlaced fields). */
#define BBC_VIDEO_MAX_WIDTH 640
#define BBC_VIDEO_MAX_HEIGHT 512
#define BBC_VIDEO_TELETEXT_FONT_SIZE 960

/* Pixels are physical BBC colours: bit 0 red, bit 1 green, bit 2 blue. */
typedef struct {
    uint16_t width;
    uint16_t height;
    /* Output scan lines per emulated scan line: 2 for bitmap modes, 1 for
     * teletext, which already holds both fields. */
    uint8_t line_repeat;
    uint8_t teletext;
    uint8_t pixels[BBC_VIDEO_MAX_WIDTH * BBC_VIDEO_MAX_HEIGHT];
} bbc_frame_t;

/* Everything the CRTC, Video ULA and SAA5050 read for one field. */
typedef struct {
    const uint8_t *crtc;            /* 18 CRTC registers */
    uint8_t ula_control;            /* &FE20 */
    const uint8_t *ula_palette;     /* 16 entries, as written to &FE21 */
    uint8_t screen_size_bits;       /* addressable latch C0 | C1 << 1 */
    /* Display memory: addresses below &3000 come from ram_low, addresses
     * from &3000 to &7FFF from ram_high (shadow RAM on the Master). Both
     * point at the &0000 base of their 32 KB view. */
    const uint8_t *ram_low;
    const uint8_t *ram_high;
    const uint8_t *ram_shadow;      /* the high view when shadow RAM shows */
    const uint8_t *teletext_font;   /* SAA5050 ROM, or NULL */
    uint32_t field;                 /* field counter for flash and blink */
} bbc_video_state_t;

void bbc_video_render(const bbc_video_state_t *state, bbc_frame_t *frame);

/* Draw one frame from its log: the state at the frame start with every
 * change applied at the character where it happened, stepping the CRTC
 * counters a scan line at a time. state supplies the memory, font and field
 * count. Returns 0, drawing nothing, when the log cannot be replayed (the
 * counters were not running, the log overflowed, or the frame is teletext):
 * the caller then uses bbc_video_render. */
int bbc_video_render_log(const bbc_vidlog_t *log,
                         const bbc_video_state_t *state, bbc_frame_t *frame);

/* Physical colour to 0xRRGGBB. */
uint32_t bbc_video_rgb(uint8_t colour);

#endif
