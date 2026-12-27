#ifndef BBC_CRTC_H
#define BBC_CRTC_H

#include <stdint.h>

/* The 6845 as the BBC wires it: character, raster and row counters stepped a
 * scan line at a time. A line lasts (R0 + 1) character clocks; the position
 * inside a line is computed from the cycle, never counted. Horizontal sync
 * position (R2) and width (R3 bits 3:0) are exposed for the renderer, which
 * places the picture from them; the counters do not use them. */

enum {
    BBC_CRTC_VSYNC_ON  = 1u << 0,   /* vertical sync starts on the next line */
    BBC_CRTC_VSYNC_OFF = 1u << 1,   /* vertical sync ends on the next line */
    BBC_CRTC_FRAME     = 1u << 2    /* a new frame starts on the next line */
};

typedef struct {
    uint8_t r[18];          /* R0 to R15 as written, R16/R17 light pen latch */
    uint8_t vc;             /* character row */
    uint8_t sc;             /* scan line in the row */
    uint8_t adjust;         /* scan lines of R5 still to run */
    uint8_t vdispen;        /* vertical display enable */
    uint8_t vsync_left;     /* lines of vertical sync still to run */
    uint8_t odd_field;      /* interlace: toggles every frame */
    uint8_t frame_count;    /* frames since reset, for cursor blink */
    uint8_t lp_full;        /* a light pen strobe is latched in R16/R17 */
    uint8_t char_cycles;    /* CPU cycles per character: 1 at 2 MHz, 2 at 1 MHz */
    uint16_t ma;            /* display address at the start of this line */
    uint16_t ma_row;        /* display address of the first line of the row */
    uint16_t line;          /* scan lines since the frame started */
    uint64_t origin;        /* CPU cycle at which this line started */
} bbc_crtc_t;

typedef void (*bbc_crtc_sink_t)(void *ctx, const bbc_crtc_t *c, uint64_t start,
                                uint32_t cycles);

void bbc_crtc_reset(bbc_crtc_t *c, uint64_t cycle);

/* R0 to R15 are masked to the bits the part keeps. */
void bbc_crtc_write(bbc_crtc_t *c, unsigned reg, uint8_t value);

/* R0 to R11 are write only and read as 0; R12 to R15 read back; R16 and R17
 * are the light pen latch. */
uint8_t bbc_crtc_read(const bbc_crtc_t *c, unsigned reg);

/* Read as the CPU does: R16 and R17 also clear the light pen flag. */
uint8_t bbc_crtc_read_clear(bbc_crtc_t *c, unsigned reg);

/* Light pen strobe: latch the display address (14 bits) in R16/R17 and set
 * the flag. The address is that of the character being scanned. */
void bbc_crtc_light_pen(bbc_crtc_t *c, uint16_t ma);

/* Status as the MC6845 reads it: bit 6 light pen register full, bit 5
 * vertical blanking. */
uint8_t bbc_crtc_status(const bbc_crtc_t *c);

/* Horizontal sync position in characters (R2) and pulse width (R3 bits 3:0,
 * 0 meaning no pulse). */
unsigned bbc_crtc_hsync_start(const bbc_crtc_t *c);
unsigned bbc_crtc_hsync_width(const bbc_crtc_t *c);

/* True when R0 and R4 are programmed, so the counters can run. */
int bbc_crtc_running(const bbc_crtc_t *c);

/* Cycles this line lasts with the registers as they are now. In interlace
 * sync and video the last line of a frame is half as long again. */
uint32_t bbc_crtc_line_cycles(const bbc_crtc_t *c);

/* Interlace sync and video: R8 bits 1:0 both set. */
int bbc_crtc_interlace_video(const bbc_crtc_t *c);

/* Interlace sync only (R8 bits 1:0 = 01): each field has whole lines, the
 * odd field's sync pulses fall half a line later. The raster addresses are
 * not halved. The renderer reads odd_field to place the pulses. */
int bbc_crtc_interlace_sync(const bbc_crtc_t *c);

/* End the current line and start the next. Returns BBC_CRTC_* flags. */
unsigned bbc_crtc_end_line(bbc_crtc_t *c);

/* Run whole lines that end at or before cycle, calling sink (may be NULL)
 * for each line before it ends. Stops after a line whose flags intersect
 * stop, leaving origin at the start of the following line. Returns the
 * accumulated flags. */
unsigned bbc_crtc_run_to(bbc_crtc_t *c, uint64_t cycle, unsigned stop,
                         bbc_crtc_sink_t sink, void *ctx);

#endif
