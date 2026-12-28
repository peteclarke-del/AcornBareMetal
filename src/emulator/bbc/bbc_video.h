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

/* Palette events a logged picture may carry and still be skipped when it
 * repeats; the compare window is at most BBC_VIDEO_WINDOW bytes a side. */
#define BBC_VIDEO_KEY_EVENTS 64
#define BBC_VIDEO_WINDOW 0xA000

/* What the last picture was drawn from, private to the renderer: the
 * registers, the display bytes it read (as copies, never where they lived: a
 * picture may be drawn from alternating copies) and the phases that matter. */
typedef struct {
    uint8_t crtc[16];
    uint8_t palette[16];
    uint8_t ula_control;
    uint8_t screen_size_bits;
    uint8_t phase;
    uint8_t logged;
    uint8_t events;
    uint8_t flash_codes;
    uint8_t split;          /* the high half reads another bank */
    uint8_t pad;
    uint32_t window_len[2];
    const uint8_t *font;
    uint64_t font_hash;
    bbc_crtc_t model;
    bbc_videv_t ev[BBC_VIDEO_KEY_EVENTS];
} bbc_vkey_t;

/* A byte of display memory expanded to the pixels of one character, for a
 * ULA control and palette. */
typedef struct {
    uint8_t valid;
    uint8_t ula;
    uint8_t palette[16];
    uint8_t have[256];      /* px[b] is filled in */
    uint8_t px[256][16];
} bbc_btab_t;

/* A teletext row as last drawn: what it was drawn from. */
#define BBC_VIDEO_TT_CHARS 53
#define BBC_VIDEO_TT_ROWS 26
typedef struct {
    uint8_t codes[BBC_VIDEO_TT_CHARS];
    uint8_t lower;
    uint8_t flash;          /* flash phase, when the row holds a flash code */
    uint8_t cursor;         /* 0xFF, or the cursor column and blink phase */
    uint8_t valid;
} bbc_ttrow_t;

typedef struct {
    uint8_t valid;
    uint8_t cur;
    uint8_t reuse;          /* rows from the last picture may be kept */
    uint8_t same_phase;     /* the blink and flash phases are as they were */
    uint32_t old_len;       /* window_len[0] of the last picture */
    bbc_ttrow_t tt[BBC_VIDEO_TT_ROWS];
    bbc_btab_t btab;
    bbc_vkey_t key;
    uint8_t window[2][2 * BBC_VIDEO_WINDOW];
} bbc_vcache_t;

/* Pixels are physical BBC colours: bit 0 red, bit 1 green, bit 2 blue. */
typedef struct {
    uint16_t width;
    uint16_t height;
    /* Output scan lines per emulated scan line: 2 for bitmap modes, 1 for
     * teletext, which already holds both fields. */
    uint8_t line_repeat;
    uint8_t teletext;
    uint8_t pixels[BBC_VIDEO_MAX_WIDTH * BBC_VIDEO_MAX_HEIGHT];
    /* Change stamps, kept after the pixels so a copy of the header and
     * picture leaves them out. A render through the cached entry points
     * advances serial and stamps each row it changed with the new value.
     * A zeroed frame has every row changed on its first render. */
    uint32_t serial;
    uint32_t changed_serial;    /* last serial that changed any row */
    uint32_t geom_serial;       /* last serial that changed the geometry */
    uint32_t row_serial[BBC_VIDEO_MAX_HEIGHT];
    uint64_t row_hash[BBC_VIDEO_MAX_HEIGHT];
    uint8_t hashed;             /* row_hash describes the pixels */
    uint32_t drawn;             /* pictures drawn rather than found unchanged */
    bbc_vcache_t cache;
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

/* The size of the display memory ring a bitmap mode scrolls through, from
 * the addressable latch bits C0 | C1 << 1: 16 KB, 8 KB, 20 KB or 10 KB. */
unsigned bbc_video_wrap_size(unsigned screen_size_bits);

/* The same as bbc_video_render and bbc_video_render_log, and the frame's
 * change stamps say which rows differ from the previous picture. */
void bbc_video_render_cached(const bbc_video_state_t *state,
                             bbc_frame_t *frame);
int bbc_video_render_log_cached(const bbc_vidlog_t *log,
                                const bbc_video_state_t *state,
                                bbc_frame_t *frame);

/* Stamping for a renderer that diffs the rows itself: begin saves the
 * geometry and advances the serial, mark_row stamps a changed row, end
 * stamps every row when the geometry moved from the saved one. */
typedef struct {
    uint16_t width;
    uint16_t height;
    uint8_t line_repeat;
    uint8_t teletext;
} bbc_frame_geom_t;

void bbc_frame_begin(bbc_frame_t *frame, bbc_frame_geom_t *saved);
void bbc_frame_mark_row(bbc_frame_t *frame, unsigned row);
void bbc_frame_end(bbc_frame_t *frame, const bbc_frame_geom_t *saved,
                   int hashed);

/* Whether row, or any row, changed in a render after the one numbered
 * serial. A reader keeps the serial it last drew and asks with it. */
int bbc_frame_row_changed_since(const bbc_frame_t *frame, unsigned row,
                                uint32_t serial);
int bbc_frame_changed_since(const bbc_frame_t *frame, uint32_t serial);

/* Physical colour to 0xRRGGBB. */
uint32_t bbc_video_rgb(uint8_t colour);

#endif
