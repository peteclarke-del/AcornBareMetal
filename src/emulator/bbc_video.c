#include "bbc_video.h"

#include <string.h>

/* Field renderer for the 6845 CRTC and the Video ULA.
 *
 * It draws a whole field from the register and memory state at the end of
 * the field. Changes made part way through a field (split modes, palette
 * changes on a raster) are not shown yet. */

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

static void render_bitmap(const bbc_video_state_t *s, bbc_frame_t *f)
{
    static const unsigned wrap_size[4] = {0x4000u, 0x5000u, 0x2000u,
                                          0x2800u};
    const uint8_t *r = s->crtc;
    unsigned chars = r[1];
    unsigned rows = r[6] & 0x7Fu;
    unsigned lines_per_row = (r[9] & 0x1Fu) + 1u;
    int fast = (s->ula_control & 0x10u) != 0u;
    unsigned char_px = fast ? 8u : 16u;
    unsigned field_chars = 10u << ((s->ula_control >> 2) & 3u);
    unsigned pixels_per_byte = field_chars / (fast ? 10u : 5u);
    unsigned pixel_px;
    unsigned ma_row = ((unsigned)(r[12] & 0x3Fu) << 8) | r[13];
    unsigned cursor_ma = ((unsigned)(r[14] & 0x3Fu) << 8) | r[15];
    int flash = (s->ula_control & 0x01u) != 0u;
    unsigned y = 0;

    if (pixels_per_byte == 0u) {
        pixels_per_byte = 1u;
    }
    pixel_px = char_px / pixels_per_byte;
    if (pixel_px == 0u) {
        pixel_px = 1u;
    }
    if (chars * char_px > BBC_VIDEO_MAX_WIDTH) {
        chars = BBC_VIDEO_MAX_WIDTH / char_px;
    }
    f->width = (uint16_t)(chars * char_px);
    f->line_repeat = 2;
    f->teletext = 0;

    for (unsigned row = 0; row < rows; row++) {
        for (unsigned ra = 0; ra < lines_per_row; ra++) {
            uint8_t *out;
            int cursor_line = cursor_on_raster(s, ra);

            if (y >= BBC_VIDEO_MAX_HEIGHT) {
                break;
            }
            out = f->pixels + (size_t)y * f->width;
            for (unsigned c = 0; c < chars; c++) {
                unsigned ma = (ma_row + c) & 0x3FFFu;
                unsigned addr = ((ma << 3) | (ra & 7u)) & 0xFFFFu;
                uint8_t byte = 0;
                uint8_t invert = 0;

                if ((ra & 8u) == 0u) {
                    if ((addr & 0x8000u) != 0u) {
                        addr -= wrap_size[s->screen_size_bits & 3u];
                    }
                    byte = display_byte(s, addr);
                }
                if (cursor_line && ma >= cursor_ma &&
                    cursor_byte(s, ma - cursor_ma)) {
                    invert = 7u;
                }
                for (unsigned p = 0; p < pixels_per_byte; p++) {
                    unsigned logical = ((byte >> 4) & 8u) |
                                       ((byte >> 3) & 4u) |
                                       ((byte >> 2) & 2u) |
                                       ((byte >> 1) & 1u);
                    uint8_t entry = s->ula_palette[logical];
                    uint8_t colour = (uint8_t)((entry & 7u) ^ 7u);

                    if (flash && (entry & 8u) != 0u) {
                        colour ^= 7u;
                    }
                    if ((ra & 8u) != 0u) {
                        colour = 0;
                    }
                    colour ^= invert;
                    memset(out, colour, pixel_px);
                    out += pixel_px;
                    byte = (uint8_t)((byte << 1) | 1u);
                }
            }
            y++;
        }
        ma_row += r[1];
    }
    f->height = (uint16_t)y;
}

void bbc_video_render(const bbc_video_state_t *state, bbc_frame_t *frame)
{
    if (state == NULL || frame == NULL) {
        return;
    }
    if ((state->ula_control & 0x02u) != 0u) {
        frame->width = 0;
        frame->height = 0;
        frame->line_repeat = 1;
        frame->teletext = 1;
        return;
    }
    render_bitmap(state, frame);
}
