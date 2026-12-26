#include "bbc_video.h"

#include <string.h>

/* Field renderer for the 6845 CRTC, the Video ULA and the SAA5050.
 *
 * It draws a whole field from the register and memory state at the end of
 * the field. Changes made part way through a field (split modes, palette
 * changes on a raster) are not shown yet. */

#define TELETEXT_CELL_WIDTH 12
#define TELETEXT_CELL_LINES 20

uint32_t bbc_video_rgb(uint8_t colour)
{
    return ((colour & 1u) ? 0xFF0000u : 0u) |
           ((colour & 2u) ? 0x00FF00u : 0u) |
           ((colour & 4u) ? 0x0000FFu : 0u);
}

/* Cursor state for the character at CRTC address ma on raster ra. Returns
 * a bit mask of the character bytes from the cursor position that show it:
 * ULA control bit 7 is the first byte, bit 6 the second, bit 5 the third
 * and fourth. */
static int cursor_on_raster(const bbc_video_state_t *s, unsigned ra)
{
    const uint8_t *r = s->crtc;
    unsigned start = r[10] & 0x1Fu;
    unsigned end = r[11] & 0x1Fu;

    switch ((r[10] >> 5) & 3u) {
    case 1:
        return 0;
    case 2:
        if ((s->field & 8u) != 0u) {
            return 0;
        }
        break;
    case 3:
        if ((s->field & 16u) != 0u) {
            return 0;
        }
        break;
    default:
        break;
    }
    return ra >= start && ra <= end;
}

static int cursor_byte(const bbc_video_state_t *s, unsigned offset)
{
    uint8_t c = s->ula_control;

    switch (offset) {
    case 0:
        return (c & 0x80u) != 0u;
    case 1:
        return (c & 0x40u) != 0u;
    case 2:
    case 3:
        return (c & 0x20u) != 0u;
    default:
        return 0;
    }
}

static uint8_t display_byte(const bbc_video_state_t *s, unsigned addr)
{
    addr &= 0x7FFFu;
    return addr < 0x3000u ? s->ram_low[addr] : s->ram_high[addr];
}

/* What the video ULA control register and the CRTC clock make of one
 * character: how many pixels it spans and how a byte unpacks into them. */
typedef struct {
    unsigned char_px;
    unsigned pixels_per_byte;
    unsigned pixel_px;
    unsigned wrap;
    int flash;
} bitmap_mode_t;

static void bitmap_mode(const bbc_video_state_t *s, bitmap_mode_t *md)
{
    static const unsigned wrap_size[4] = {0x4000u, 0x5000u, 0x2000u,
                                          0x2800u};
    int fast = (s->ula_control & 0x10u) != 0u;
    unsigned field_chars = 10u << ((s->ula_control >> 2) & 3u);

    md->char_px = fast ? 8u : 16u;
    md->pixels_per_byte = field_chars / (fast ? 10u : 5u);
    if (md->pixels_per_byte == 0u) {
        md->pixels_per_byte = 1u;
    }
    md->pixel_px = md->char_px / md->pixels_per_byte;
    if (md->pixel_px == 0u) {
        md->pixel_px = 1u;
    }
    md->wrap = wrap_size[s->screen_size_bits & 3u];
    md->flash = (s->ula_control & 0x01u) != 0u;
}

/* Characters first to first + count - 1 of one scan line, written from out,
 * which points at the pixel where character first starts. ma_row is the
 * display address of the row's first character and ra the raster. */
static void bitmap_span(const bbc_video_state_t *s, const bitmap_mode_t *md,
                        uint8_t *out, unsigned ma_row, unsigned ra,
                        unsigned first, unsigned count, unsigned cursor_ma,
                        int cursor_line)
{
    for (unsigned c = first; c < first + count; c++) {
        unsigned ma = (ma_row + c) & 0x3FFFu;
        unsigned addr = ((ma << 3) | (ra & 7u)) & 0xFFFFu;
        uint8_t byte = 0;
        uint8_t invert = 0;

        if ((ra & 8u) == 0u) {
            if ((addr & 0x8000u) != 0u) {
                addr -= md->wrap;
            }
            byte = display_byte(s, addr);
        }
        if (cursor_line && ma >= cursor_ma &&
            cursor_byte(s, ma - cursor_ma)) {
            invert = 7u;
        }
        for (unsigned p = 0; p < md->pixels_per_byte; p++) {
            unsigned logical = ((byte >> 4) & 8u) | ((byte >> 3) & 4u) |
                               ((byte >> 2) & 2u) | ((byte >> 1) & 1u);
            uint8_t entry = s->ula_palette[logical];
            uint8_t colour = (uint8_t)((entry & 7u) ^ 7u);

            if (md->flash && (entry & 8u) != 0u) {
                colour ^= 7u;
            }
            if ((ra & 8u) != 0u) {
                colour = 0;
            }
            colour ^= invert;
            memset(out, colour, md->pixel_px);
            out += md->pixel_px;
            byte = (uint8_t)((byte << 1) | 1u);
        }
    }
}

static void render_bitmap(const bbc_video_state_t *s, bbc_frame_t *f)
{
    const uint8_t *r = s->crtc;
    bitmap_mode_t md;
    unsigned chars = r[1];
    unsigned rows = r[6] & 0x7Fu;
    unsigned lines_per_row = (r[9] & 0x1Fu) + 1u;
    unsigned ma_row = ((unsigned)(r[12] & 0x3Fu) << 8) | r[13];
    unsigned cursor_ma = ((unsigned)(r[14] & 0x3Fu) << 8) | r[15];
    unsigned y = 0;

    bitmap_mode(s, &md);
    if (chars * md.char_px > BBC_VIDEO_MAX_WIDTH) {
        chars = BBC_VIDEO_MAX_WIDTH / md.char_px;
    }
    f->width = (uint16_t)(chars * md.char_px);
    f->line_repeat = 2;
    f->teletext = 0;

    for (unsigned row = 0; row < rows; row++) {
        for (unsigned ra = 0; ra < lines_per_row; ra++) {
            if (y >= BBC_VIDEO_MAX_HEIGHT) {
                break;
            }
            bitmap_span(s, &md, f->pixels + (size_t)y * f->width, ma_row, ra,
                        0, chars, cursor_ma, cursor_on_raster(s, ra));
            y++;
        }
        ma_row += r[1];
    }
    f->height = (uint16_t)y;
}

/* Dots of one font row as six bits, bit 5 the leftmost; the sixth dot is
 * the gap between characters. */
static unsigned font_row(const uint8_t *font, uint8_t ch, int row)
{
    if (font == NULL || row < 0 || row > 9 || ch < 0x20u) {
        return 0;
    }
    return (unsigned)(font[(ch - 0x20u) * 10u + (unsigned)row] & 0x1Fu) << 1;
}

/* Twelve half-dots for virtual line v (0..19) of a character, with the
 * SAA5050 character rounding: on the second line of each font row, a
 * diagonal step to the neighbouring row is filled by half a dot. */
static unsigned alpha_halfdots(const uint8_t *font, uint8_t ch, unsigned v)
{
    int row = (int)(v >> 1);
    unsigned a = font_row(font, ch, row);
    unsigned b = font_row(font, ch, (v & 1u) ? row + 1 : row - 1);
    unsigned out = 0;

    for (int x = 0; x < 6; x++) {
        int bit = 5 - x;
        int on = (a >> bit) & 1u;
        int left = x > 0 ? (int)((a >> (bit + 1)) & 1u) : 0;
        int right = x < 5 ? (int)((a >> (bit - 1)) & 1u) : 0;
        int below = (b >> bit) & 1u;
        int below_left = x > 0 ? (int)((b >> (bit + 1)) & 1u) : 0;
        int below_right = x < 5 ? (int)((b >> (bit - 1)) & 1u) : 0;
        unsigned pair = 0;

        if (on) {
            pair = 3u;
        } else {
            if (left && below && !below_left) {
                pair |= 2u;
            }
            if (right && below && !below_right) {
                pair |= 1u;
            }
        }
        out |= pair << (10 - 2 * x);
    }
    return out;
}

/* Twelve half-dots for virtual line v of a mosaic character. */
static unsigned mosaic_halfdots(uint8_t ch, unsigned v, int separated)
{
    unsigned block_row;
    unsigned last_line;
    unsigned bits;
    unsigned out = 0;

    if (v < 6u) {
        block_row = 0;
        last_line = 5;
    } else if (v < 14u) {
        block_row = 1;
        last_line = 13;
    } else {
        block_row = 2;
        last_line = 19;
    }
    bits = block_row == 2u ? (unsigned)(((ch >> 4) & 1u) | ((ch >> 5) & 2u))
                           : (unsigned)((ch >> (block_row * 2u)) & 3u);
    if (bits & 1u) {
        out |= 0xFC0u;
    }
    if (bits & 2u) {
        out |= 0x03Fu;
    }
    if (separated) {
        if (v + 1u >= last_line) {
            return 0;
        }
        out &= 0xF3Cu;
    }
    return out;
}

static int is_mosaic(uint8_t ch)
{
    return (ch & 0x20u) != 0u;
}

static void render_teletext(const bbc_video_state_t *s, bbc_frame_t *f)
{
    const uint8_t *r = s->crtc;
    unsigned chars = r[1];
    unsigned rows = r[6] & 0x7Fu;
    unsigned ma_row = ((unsigned)(r[12] & 0x3Fu) << 8) | r[13];
    unsigned cursor_ma = ((unsigned)(r[14] & 0x3Fu) << 8) | r[15];
    int flash_visible = (s->field % 48u) < 36u;
    int lower_half = 0;

    if (chars * TELETEXT_CELL_WIDTH > BBC_VIDEO_MAX_WIDTH) {
        chars = BBC_VIDEO_MAX_WIDTH / TELETEXT_CELL_WIDTH;
    }
    if (rows * TELETEXT_CELL_LINES > BBC_VIDEO_MAX_HEIGHT) {
        rows = BBC_VIDEO_MAX_HEIGHT / TELETEXT_CELL_LINES;
    }
    f->width = (uint16_t)(chars * TELETEXT_CELL_WIDTH);
    f->height = (uint16_t)(rows * TELETEXT_CELL_LINES);
    f->line_repeat = 1;
    f->teletext = 1;

    for (unsigned row = 0; row < rows; row++) {
        int row_has_double = 0;

        for (unsigned line = 0; line < TELETEXT_CELL_LINES; line++) {
            uint8_t *out = f->pixels +
                           (size_t)(row * TELETEXT_CELL_LINES + line) *
                               f->width;
            uint8_t fg = 7;
            uint8_t bg = 0;
            int graphics = 0;
            int separated = 0;
            int hold = 0;
            int flash = 0;
            int dbl = 0;
            int conceal = 0;
            uint8_t held = 0x20;
            int held_separated = 0;

            for (unsigned c = 0; c < chars; c++) {
                unsigned ma = (ma_row + c) & 0x3FFFu;
                uint8_t code = (uint8_t)(display_byte(s, 0x7C00u |
                                                          (ma & 0x3FFu)) &
                                         0x7Fu);
                uint8_t shown = 0x20;
                int shown_mosaic = 0;
                int shown_separated = separated;
                uint8_t next_fg = fg;
                int next_graphics = graphics;
                int next_flash = flash;
                int next_dbl = dbl;
                int next_hold = hold;
                unsigned dots;
                unsigned v;

                if (code < 0x20u) {
                    /* Set-at codes act on this cell, set-after on the next. */
                    switch (code) {
                    case 0x01: case 0x02: case 0x03: case 0x04:
                    case 0x05: case 0x06: case 0x07:
                        next_fg = code;
                        next_graphics = 0;
                        conceal = 0;
                        break;
                    case 0x11: case 0x12: case 0x13: case 0x14:
                    case 0x15: case 0x16: case 0x17:
                        next_fg = (uint8_t)(code & 7u);
                        next_graphics = 1;
                        conceal = 0;
                        break;
                    case 0x08:
                        next_flash = 1;
                        break;
                    case 0x09:
                        flash = 0;
                        next_flash = 0;
                        break;
                    case 0x0C:
                        if (dbl) {
                            held = 0x20;
                        }
                        dbl = 0;
                        next_dbl = 0;
                        break;
                    case 0x0D:
                        next_dbl = 1;
                        row_has_double = 1;
                        break;
                    case 0x18:
                        conceal = 1;
                        break;
                    case 0x19:
                        separated = 0;
                        break;
                    case 0x1A:
                        separated = 1;
                        break;
                    case 0x1C:
                        bg = 0;
                        break;
                    case 0x1D:
                        bg = fg;
                        break;
                    case 0x1E:
                        hold = 1;
                        next_hold = 1;
                        break;
                    case 0x1F:
                        next_hold = 0;
                        break;
                    default:
                        break;
                    }
                    if (graphics && hold) {
                        shown = held;
                        shown_mosaic = 1;
                        shown_separated = held_separated;
                    }
                } else if (graphics && is_mosaic(code)) {
                    shown = code;
                    shown_mosaic = 1;
                    held = code;
                    held_separated = separated;
                } else {
                    shown = code;
                }

                if (dbl) {
                    v = lower_half ? 10u + line / 2u : line / 2u;
                } else {
                    v = line;
                }
                if (lower_half && !dbl) {
                    dots = 0;
                } else if (conceal || (flash && !flash_visible)) {
                    dots = 0;
                } else if (shown_mosaic) {
                    dots = mosaic_halfdots(shown, v, shown_separated);
                } else {
                    dots = alpha_halfdots(s->teletext_font, shown, v);
                }

                {
                    uint8_t invert = 0;
                    if (ma == cursor_ma && (s->ula_control & 0x40u) != 0u &&
                        cursor_on_raster(s, line)) {
                        invert = 7u;
                    }
                    for (int x = 11; x >= 0; x--) {
                        *out++ = (uint8_t)((((dots >> x) & 1u) ? fg : bg) ^
                                           invert);
                    }
                }

                if (next_graphics != graphics) {
                    held = 0x20;
                }
                if (next_dbl != dbl) {
                    held = 0x20;
                }
                fg = next_fg;
                graphics = next_graphics;
                flash = next_flash;
                dbl = next_dbl;
                hold = next_hold;
            }
        }
        lower_half = row_has_double && !lower_half;
        ma_row += r[1];
    }
}

void bbc_video_render(const bbc_video_state_t *state, bbc_frame_t *frame)
{
    if (state == NULL || frame == NULL) {
        return;
    }
    if ((state->ula_control & 0x02u) != 0u) {
        render_teletext(state, frame);
    } else {
        render_bitmap(state, frame);
    }
}
