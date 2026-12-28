#include "bbc_video.h"

#include <stddef.h>
#include <string.h>
#include "bytes_equal.h"

#include "bbc_crtc.h"

/* Renderer for the 6845 CRTC, the Video ULA and the SAA5050.
 *
 * bbc_video_render draws a whole field from the register and memory state
 * at the end of the field; it is the path for a frame with no changes.
 * bbc_video_render_log draws a frame whose registers changed, applying each
 * change at the character clock where it happened. Display memory is read
 * as it is when the frame is drawn. */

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

unsigned bbc_video_wrap_size(unsigned screen_size_bits)
{
    static const unsigned size[4] = {0x4000u, 0x2000u, 0x5000u, 0x2800u};

    return size[screen_size_bits & 3u];
}

static void bitmap_mode(const bbc_video_state_t *s, bitmap_mode_t *md)
{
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
    md->wrap = bbc_video_wrap_size(s->screen_size_bits);
    md->flash = (s->ula_control & 0x01u) != 0u;
}

/* Make t describe the ULA control and palette in s. Entries are filled on
 * first use, so a palette that changes every scan line costs only the bytes
 * the line draws. */
static void btab_build(const bbc_video_state_t *s, bbc_btab_t *t)
{
    if (t->valid != 0u && t->ula == s->ula_control &&
        memcmp(t->palette, s->ula_palette, sizeof(t->palette)) == 0) {
        return;
    }
    memset(t->have, 0, sizeof(t->have));
    t->ula = s->ula_control;
    memcpy(t->palette, s->ula_palette, sizeof(t->palette));
    t->valid = 1;
}

/* The pixels of display byte b, filled in when first asked for. */
static const uint8_t *btab_entry(bbc_btab_t *t, const bitmap_mode_t *md,
                                 uint8_t b)
{
    uint8_t *out = t->px[b];

    if (t->have[b] == 0u) {
        uint8_t byte = b;

        for (unsigned p = 0; p < md->pixels_per_byte; p++) {
            unsigned logical = ((byte >> 4) & 8u) | ((byte >> 3) & 4u) |
                               ((byte >> 2) & 2u) | ((byte >> 1) & 1u);
            uint8_t entry = t->palette[logical];
            uint8_t colour = (uint8_t)((entry & 7u) ^ 7u);

            if (md->flash && (entry & 8u) != 0u) {
                colour ^= 7u;
            }
            memset(out + p * md->pixel_px, colour, md->pixel_px);
            byte = (uint8_t)((byte << 1) | 1u);
        }
        t->have[b] = 1;
    }
    return out;
}

/* Characters first to first + count - 1 of one scan line, written from out,
 * which points at the pixel where character first starts. ma_row is the
 * display address of the row's first character and ra the raster. */
static void bitmap_span(const bbc_video_state_t *s, const bitmap_mode_t *md,
                        bbc_btab_t *tbl, uint8_t *out, unsigned ma_row,
                        unsigned ra, unsigned first, unsigned count,
                        unsigned cursor_ma, int cursor_line)
{
    uint8_t *o = out;
    unsigned cpx = md->char_px;
    int blank = (ra & 8u) != 0u;

    for (unsigned c = first; c < first + count; c++) {
        if (blank) {
            memset(o, 0, cpx);
        } else {
            unsigned ma = (ma_row + c) & 0x3FFFu;
            unsigned addr = ((ma << 3) | (ra & 7u)) & 0xFFFFu;
            const uint8_t *px;

            if ((addr & 0x8000u) != 0u) {
                addr -= md->wrap;
            }
            px = btab_entry(tbl, md, display_byte(s, addr));
            if (cpx == 8u) {
                memcpy(o, px, 8);
            } else {
                memcpy(o, px, 16);
            }
        }
        o += cpx;
    }
    if (!cursor_line) {
        return;
    }
    /* The cursor inverts up to four characters from its address. */
    for (unsigned k = 0; k < 4u; k++) {
        unsigned c = (cursor_ma - ma_row + k) & 0x3FFFu;

        if (cursor_ma + k > 0x3FFFu || !cursor_byte(s, k) || c < first ||
            c >= first + count) {
            continue;
        }
        for (unsigned i = 0; i < cpx; i++) {
            out[(c - first) * cpx + i] ^= 7u;
        }
    }
}

/* skip, when given, has a flag per character row that is left as it is. */
static void render_bitmap(const bbc_video_state_t *s, bbc_frame_t *f,
                          bbc_btab_t *tbl, const uint8_t *skip)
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
    btab_build(s, tbl);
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
            if (skip != NULL && skip[row & 0x7Fu] != 0u) {
                y++;
                continue;
            }
            bitmap_span(s, &md, tbl, f->pixels + (size_t)y * f->width, ma_row, ra,
                        0, chars, cursor_ma, cursor_on_raster(s, ra));
            y++;
        }
        ma_row += r[1];
    }
    f->height = (uint16_t)y;
}

/* Dots of one font row as six bits, bit 5 the leftmost; the sixth dot is
 * the gap between characters. */
/* The five font bits fill dot columns 1 to 5 of the six dot cell; column 0 is
 * the gap on the left. */
static unsigned font_row(const uint8_t *font, uint8_t ch, int row)
{
    if (font == NULL || row < 0 || row > 9 || ch < 0x20u) {
        return 0;
    }
    return (unsigned)(font[(ch - 0x20u) * 10u + (unsigned)row] & 0x1Fu);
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

/* SAA5050 state for one scan line. It is reset at the start of each line and
 * carried across the character spans of that line. */
typedef struct {
    uint8_t fg;
    uint8_t bg;
    uint8_t held;
    uint8_t held_separated;
    uint8_t graphics;
    uint8_t separated;
    uint8_t hold;
    uint8_t flash;
    uint8_t dbl;
    uint8_t conceal;
} tt_state_t;

static void tt_reset(tt_state_t *st)
{
    memset(st, 0, sizeof(*st));
    st->fg = 7;
    st->held = 0x20;
}

static uint8_t tt_code(const bbc_video_state_t *s, unsigned ma)
{
    return (uint8_t)(display_byte(s, 0x7C00u | (ma & 0x3FFu)) & 0x7Fu);
}

/* Whether a row holds a double height code: the row below it then shows the
 * lower halves. */
static int tt_row_has_double(const bbc_video_state_t *s, unsigned ma_row,
                             unsigned chars)
{
    for (unsigned c = 0; c < chars; c++) {
        if (tt_code(s, (ma_row + c) & 0x3FFFu) == 0x0Du) {
            return 1;
        }
    }
    return 0;
}

/* Draw characters first .. first + count - 1 of virtual line 'line' (0..19)
 * of a row into out, twelve pixels each. */
static void tt_span(const bbc_video_state_t *s, tt_state_t *st, uint8_t *out,
                    unsigned ma_row, unsigned first, unsigned count,
                    unsigned line, int lower_half, int flash_visible,
                    unsigned cursor_ma)
{
    for (unsigned c = first; c < first + count; c++) {
        unsigned ma = (ma_row + c) & 0x3FFFu;
        uint8_t code = tt_code(s, ma);
        uint8_t shown = 0x20;
        int shown_mosaic = 0;
        int shown_separated = st->separated;
        uint8_t next_fg = st->fg;
        int next_graphics = st->graphics;
        int next_flash = st->flash;
        int next_dbl = st->dbl;
        int next_hold = st->hold;
        unsigned dots;
        unsigned v;

        if (code < 0x20u) {
            /* Set-at codes act on this cell, set-after on the next. */
            switch (code) {
            case 0x01: case 0x02: case 0x03: case 0x04:
            case 0x05: case 0x06: case 0x07:
                next_fg = code;
                next_graphics = 0;
                st->conceal = 0;
                break;
            case 0x11: case 0x12: case 0x13: case 0x14:
            case 0x15: case 0x16: case 0x17:
                next_fg = (uint8_t)(code & 7u);
                next_graphics = 1;
                st->conceal = 0;
                break;
            case 0x08:
                next_flash = 1;
                break;
            case 0x09:
                st->flash = 0;
                next_flash = 0;
                break;
            case 0x0C:
                if (st->dbl) {
                    st->held = 0x20;
                }
                st->dbl = 0;
                next_dbl = 0;
                break;
            case 0x0D:
                next_dbl = 1;
                break;
            case 0x18:
                st->conceal = 1;
                break;
            case 0x19:
                st->separated = 0;
                break;
            case 0x1A:
                st->separated = 1;
                break;
            case 0x1C:
                st->bg = 0;
                break;
            case 0x1D:
                st->bg = st->fg;
                break;
            case 0x1E:
                st->hold = 1;
                next_hold = 1;
                break;
            case 0x1F:
                next_hold = 0;
                break;
            default:
                break;
            }
            if (st->graphics && st->hold) {
                shown = st->held;
                shown_mosaic = 1;
                shown_separated = st->held_separated;
            }
        } else if (st->graphics && is_mosaic(code)) {
            shown = code;
            shown_mosaic = 1;
            st->held = code;
            st->held_separated = st->separated;
        } else {
            shown = code;
        }

        if (st->dbl) {
            v = lower_half ? 10u + line / 2u : line / 2u;
        } else {
            v = line;
        }
        if (lower_half && !st->dbl) {
            dots = 0;
        } else if (st->conceal || (st->flash && !flash_visible)) {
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
                *out++ = (uint8_t)((((dots >> x) & 1u) ? st->fg : st->bg) ^
                                   invert);
            }
        }

        if (next_graphics != st->graphics || next_dbl != st->dbl) {
            st->held = 0x20;
        }
        st->fg = next_fg;
        st->graphics = (uint8_t)next_graphics;
        st->flash = (uint8_t)next_flash;
        st->dbl = (uint8_t)next_dbl;
        st->hold = (uint8_t)next_hold;
    }
}

static unsigned phase_bits(const bbc_video_state_t *s)
{
    switch ((s->crtc[10] >> 5) & 3u) {
    case 2:
        return (s->field >> 3) & 1u;
    case 3:
        return (s->field >> 4) & 1u;
    default:
        return 0;
    }
}

/* Draw the teletext rows of a field. With a cache, a row whose source is
 * what it was drawn from last time is left as it is; the returned mask has a
 * bit for each row drawn. */
static uint32_t render_teletext(const bbc_video_state_t *s, bbc_frame_t *f,
                                bbc_vcache_t *tc)
{
    const uint8_t *r = s->crtc;
    unsigned chars = r[1];
    unsigned rows = r[6] & 0x7Fu;
    unsigned ma_row = ((unsigned)(r[12] & 0x3Fu) << 8) | r[13];
    unsigned cursor_ma = ((unsigned)(r[14] & 0x3Fu) << 8) | r[15];
    /* The SAA5050 flash counter is six bits of the field count: hidden for
     * the first 16 fields of 64. */
    int flash_visible = (s->field & 63u) >= 16u;
    int lower_half = 0;
    uint32_t drawn = 0;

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
        int has_double = tt_row_has_double(s, ma_row, chars);

        if (tc != NULL) {
            bbc_ttrow_t *t = &tc->tt[row];
            bbc_ttrow_t now;
            unsigned col = (cursor_ma - ma_row) & 0x3FFFu;
            int flash = 0;

            memset(&now, 0, sizeof(now));
            for (unsigned c = 0; c < chars; c++) {
                now.codes[c] = tt_code(s, (ma_row + c) & 0x3FFFu);
                flash |= now.codes[c] == 0x08u;
            }
            now.lower = (uint8_t)lower_half;
            now.flash = (uint8_t)(flash && flash_visible);
            now.cursor = (s->ula_control & 0x40u) != 0u && col < chars
                             ? (uint8_t)(col | (phase_bits(s) << 6))
                             : 0xFFu;
            now.valid = 1;
            if (tc->reuse != 0u && memcmp(t, &now, sizeof(now)) == 0) {
                lower_half = has_double && !lower_half;
                ma_row += r[1];
                continue;
            }
            *t = now;
            drawn |= 1u << row;
        }
        for (unsigned line = 0; line < TELETEXT_CELL_LINES; line++) {
            tt_state_t st;

            tt_reset(&st);
            tt_span(s, &st,
                    f->pixels + (size_t)(row * TELETEXT_CELL_LINES + line) *
                                    f->width,
                    ma_row, 0, chars, line, lower_half, flash_visible,
                    cursor_ma);
        }
        lower_half = has_double && !lower_half;
        ma_row += r[1];
    }
    return drawn;
}

void bbc_video_render(const bbc_video_state_t *state, bbc_frame_t *frame)
{
    if (state == NULL || frame == NULL) {
        return;
    }
    if ((state->ula_control & 0x02u) != 0u) {
        render_teletext(state, frame, NULL);
    } else {
        bbc_btab_t t;

        t.valid = 0;
        render_bitmap(state, frame, &t, NULL);
    }
}

/* Scan lines replayed at most: a frame whose counters never wrap stops here. */
#define REPLAY_MAX_LINES 1024

typedef struct {
    bbc_video_state_t s;
    bitmap_mode_t md;
    bbc_btab_t tbl;
    unsigned skew;      /* characters the display is delayed by (R8 bits 5:4) */
    bbc_frame_t *f;
    unsigned width;
    unsigned x;         /* pixel column the next character starts at */
    unsigned shown;     /* characters drawn on this line so far */
    /* Teletext: the SAA5050 state of the two virtual lines a scan line
     * carries, and where the row stands. */
    int tele;
    tt_state_t tt[2];
    unsigned row;
    int has_double;
    int lower_half;
} replay_t;

/* Draw characters up to 'upto' of the line being replayed, with the state in
 * force now. */
static void replay_draw(replay_t *r, const bbc_crtc_t *c, unsigned y,
                        unsigned upto)
{
    unsigned chars = r->s.crtc[1];
    unsigned count;

    if (r->skew == 3u && !r->tele) {
        return;
    }
    if (upto > chars) {
        upto = chars;
    }
    if (upto <= r->shown) {
        return;
    }
    count = upto - r->shown;
    if (r->tele) {
        unsigned cursor_ma = ((unsigned)(r->s.crtc[14] & 0x3Fu) << 8) |
                             r->s.crtc[15];
        int flash_visible = (r->s.field & 63u) >= 16u;

        if (r->x + count * TELETEXT_CELL_WIDTH > r->width) {
            count = r->x < r->width
                        ? (r->width - r->x) / TELETEXT_CELL_WIDTH
                        : 0u;
        }
        for (unsigned k = 0; count != 0u && k < 2u; k++) {
            unsigned v = 2u * c->sc + k;

            if (v < TELETEXT_CELL_LINES) {
                tt_span(&r->s, &r->tt[k],
                        r->f->pixels + (size_t)(r->row * TELETEXT_CELL_LINES +
                                                v) * r->width + r->x,
                        c->ma_row, r->shown, count, v, r->lower_half,
                        flash_visible, cursor_ma);
            }
        }
        r->x += (upto - r->shown) * TELETEXT_CELL_WIDTH;
        r->shown = upto;
        (void)y;
        return;
    }
    if (r->x + count * r->md.char_px > r->width) {
        count = r->x < r->width ? (r->width - r->x) / r->md.char_px : 0u;
    }
    if (count != 0u) {
        unsigned cursor_ma = ((unsigned)(r->s.crtc[14] & 0x3Fu) << 8) |
                             r->s.crtc[15];

        /* With interlace sync and video a field carries every other raster.
         * The picture shows both: the scan line the counters are on and the
         * one after it hold the even and odd raster, as a whole frame does. */
        unsigned lines = bbc_crtc_interlace_video(c) ? 2u : 1u;

        btab_build(&r->s, &r->tbl);

        for (unsigned k = 0; k < lines; k++) {
            unsigned ra = lines == 2u ? ((c->sc & 3u) << 1) | k : c->sc;

            bitmap_span(&r->s, &r->md, &r->tbl,
                        r->f->pixels + (size_t)(y + k) * r->width + r->x,
                        c->ma_row, ra, r->shown, count, cursor_ma,
                        cursor_on_raster(&r->s, ra));
        }
    }
    r->x += (upto - r->shown) * r->md.char_px;
    r->shown = upto;
}

static void replay_apply(replay_t *r, bbc_crtc_t *c, uint8_t *crtc,
                         uint8_t *palette, const bbc_videv_t *e,
                         const bbc_video_state_t *base)
{
    switch (e->kind) {
    case BBC_VEV_CRTC:
        crtc[e->reg] = e->value;
        bbc_crtc_write(c, e->reg, e->value);
        break;
    case BBC_VEV_ULA:
        r->s.ula_control = e->value;
        c->char_cycles = (e->value & 0x10u) != 0u ? 1u : 2u;
        break;
    case BBC_VEV_PALETTE:
        palette[(e->value >> 4) & 0x0Fu] = e->value;
        break;
    case BBC_VEV_LATCH:
        r->s.screen_size_bits = (uint8_t)((r->s.screen_size_bits &
                                           ~(1u << (e->reg - 4u))) |
                                          (e->value << (e->reg - 4u)));
        break;
    default:
        r->s.ram_high = e->value != 0u ? base->ram_shadow : base->ram_low;
        break;
    }
    bitmap_mode(&r->s, &r->md);
}

int bbc_video_render_log(const bbc_vidlog_t *log,
                         const bbc_video_state_t *base, bbc_frame_t *frame)
{
    uint8_t crtc[18];
    uint8_t palette[16];
    replay_t r;
    bbc_crtc_t c;
    uint64_t t0;
    unsigned ev = 0;
    unsigned y = 0;
    unsigned chars;

    if (log == NULL || base == NULL || frame == NULL || !log->exact ||
        log->overflow) {
        return 0;
    }
    /* A picture that switches between teletext and bitmap is not replayed. */
    for (unsigned i = 0; i < log->count; i++) {
        if (log->ev[i].kind == BBC_VEV_ULA &&
            ((log->ev[i].value ^ log->ula_control) & 2u) != 0u) {
            return 0;
        }
    }
    memcpy(crtc, log->crtc, sizeof(crtc));
    memcpy(palette, log->palette, sizeof(palette));
    r.s = *base;
    r.s.crtc = crtc;
    r.s.ula_palette = palette;
    r.s.ula_control = log->ula_control;
    r.s.screen_size_bits = (uint8_t)(log->latch[0] | (log->latch[1] << 1));
    r.s.ram_high = log->shadow != 0u ? base->ram_shadow : base->ram_low;
    r.f = frame;
    r.tbl.valid = 0;
    bitmap_mode(&r.s, &r.md);
    r.tele = (log->ula_control & 0x02u) != 0u;
    r.row = 0;
    r.has_double = 0;
    r.lower_half = 0;
    chars = crtc[1];
    if (r.tele) {
        if (chars * TELETEXT_CELL_WIDTH > BBC_VIDEO_MAX_WIDTH) {
            chars = BBC_VIDEO_MAX_WIDTH / TELETEXT_CELL_WIDTH;
        }
        r.width = chars * TELETEXT_CELL_WIDTH;
    } else {
        if (chars * r.md.char_px > BBC_VIDEO_MAX_WIDTH) {
            chars = BBC_VIDEO_MAX_WIDTH / r.md.char_px;
        }
        r.width = chars * r.md.char_px;
    }
    frame->width = (uint16_t)r.width;
    frame->line_repeat = r.tele ? 1 : 2;
    frame->teletext = (uint8_t)r.tele;

    c = log->model;
    t0 = c.origin;
    for (unsigned n = 0; n < REPLAY_MAX_LINES; n++) {
        uint64_t start = c.origin;
        uint64_t end = start + bbc_crtc_line_cycles(&c);
        unsigned step = !r.tele && bbc_crtc_interlace_video(&c) ? 2u : 1u;
        int show = c.vdispen != 0u && y + step <= BBC_VIDEO_MAX_HEIGHT;

        if (show && r.tele) {
            /* Rows of twenty virtual lines, two to a scan line. */
            if (c.sc == 0u || y == 0u) {
                if (y != 0u) {
                    r.lower_half = r.has_double && !r.lower_half;
                    r.row++;
                }
                r.has_double = tt_row_has_double(&r.s, c.ma_row, chars);
            }
            show = (r.row + 1u) * TELETEXT_CELL_LINES <= BBC_VIDEO_MAX_HEIGHT;
        }
        r.skew = (r.s.crtc[8] >> 4) & 3u;
        /* MODE 7 programs a delay of one character (R8 &93) to line the
         * SAA5050 up with the sync pulses; the picture keeps to the left
         * edge, as the whole-field path draws it. */
        r.x = r.skew < 3u && !r.tele ? r.skew * r.md.char_px : 0u;
        r.shown = 0;
        if (show && r.tele) {
            for (unsigned k = 0; k < 2u; k++) {
                unsigned v = 2u * c.sc + k;

                tt_reset(&r.tt[k]);
                if (v < TELETEXT_CELL_LINES) {
                    memset(frame->pixels + (size_t)(r.row *
                               TELETEXT_CELL_LINES + v) * r.width,
                           0, r.width);
                }
            }
        } else if (show) {
            memset(frame->pixels + (size_t)y * r.width, 0, r.width * step);
        }
        while (ev < log->count && t0 + log->ev[ev].cycle < end) {
            uint64_t when = t0 + log->ev[ev].cycle;
            /* The character after the one on the beam when the write lands. */
            unsigned at = when < start
                              ? 0u
                              : (unsigned)((when - start) / c.char_cycles) + 1u;

            if (show) {
                replay_draw(&r, &c, y, at);
            }
            replay_apply(&r, &c, crtc, palette, &log->ev[ev], base);
            ev++;
        }
        if (show) {
            replay_draw(&r, &c, y, r.s.crtc[1]);
            y += step;
        }
        /* The picture ends where the next one starts, at vertical sync. */
        if ((bbc_crtc_end_line(&c) & BBC_CRTC_VSYNC_ON) != 0u) {
            break;
        }
        c.origin = end;
    }
    frame->height = (uint16_t)(r.tele ? (y != 0u ? (r.row + 1u) *
                                                       TELETEXT_CELL_LINES
                                                 : 0u)
                                      : y);
    return 1;
}

void bbc_frame_begin(bbc_frame_t *f, bbc_frame_geom_t *saved)
{
    saved->width = f->width;
    saved->height = f->height;
    saved->line_repeat = f->line_repeat;
    saved->teletext = f->teletext;
    f->serial++;
}

void bbc_frame_mark_row(bbc_frame_t *f, unsigned row)
{
    f->row_serial[row] = f->serial;
    f->changed_serial = f->serial;
}

static int geom_moved(const bbc_frame_t *f, const bbc_frame_geom_t *g)
{
    return g->width != f->width || g->height != f->height ||
           g->line_repeat != f->line_repeat || g->teletext != f->teletext;
}

void bbc_frame_end(bbc_frame_t *f, const bbc_frame_geom_t *saved, int hashed)
{
    if (geom_moved(f, saved)) {
        f->geom_serial = f->serial;
        for (unsigned y = 0; y < f->height; y++) {
            bbc_frame_mark_row(f, y);
        }
        f->changed_serial = f->serial;
    }
    f->hashed = (uint8_t)hashed;
    if (!hashed) {
        f->cache.valid = 0;
    }
}

/* FNV-1a over 64 bit words; rows are a multiple of 8 pixels except in odd
 * geometries, so the tail goes a byte at a time. */
static uint64_t row_hash(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ull;
    size_t i = 0;

    for (; i + 8u <= n; i += 8u) {
        uint64_t w;

        memcpy(&w, p + i, 8);
        h = (h ^ w) * 1099511628211ull;
        h ^= h >> 29;
    }
    for (; i < n; i++) {
        h = (h ^ p[i]) * 1099511628211ull;
    }
    return h;
}

/* Stamp the rows whose pixels differ from the last hashed picture. */
static void stamp_rows(bbc_frame_t *f, const bbc_frame_geom_t *saved)
{
    int same = f->hashed != 0u && !geom_moved(f, saved);

    for (unsigned y = 0; y < f->height; y++) {
        uint64_t h = row_hash(f->pixels + (size_t)y * f->width, f->width);

        if (!same || h != f->row_hash[y]) {
            bbc_frame_mark_row(f, y);
        }
        f->row_hash[y] = h;
    }
    bbc_frame_end(f, saved, 1);
}

/* Copy the display bytes a bitmap picture reads, character by character as
 * the renderer addresses them, for up to max_rows rows from ma_start. Returns
 * the length, or -1 when the window does not fit in cap. */
static int gather_bitmap(const bbc_video_state_t *s, unsigned ma_start,
                         unsigned max_rows, uint8_t *dst, unsigned cap)
{
    bitmap_mode_t md;
    unsigned chars = s->crtc[1];
    unsigned lines = (s->crtc[9] & 0x1Fu) + 1u;
    unsigned rows = max_rows;
    unsigned n = 0;
    unsigned ma_row = ma_start;

    bitmap_mode(s, &md);
    if (chars * md.char_px > BBC_VIDEO_MAX_WIDTH) {
        chars = BBC_VIDEO_MAX_WIDTH / md.char_px;
    }
    if (rows * lines > BBC_VIDEO_MAX_HEIGHT) {
        rows = (BBC_VIDEO_MAX_HEIGHT + lines - 1u) / lines;
    }
    if (rows * chars * 8u > cap) {
        return -1;
    }
    for (unsigned row = 0; row < rows; row++) {
        for (unsigned c = 0; c < chars; c++) {
            unsigned addr = (((ma_row + c) & 0x3FFFu) << 3) & 0xFFFFu;

            if ((addr & 0x8000u) != 0u) {
                addr -= md.wrap;
            }
            addr &= 0x7FFFu;
            memcpy(dst + n, (addr < 0x3000u ? s->ram_low : s->ram_high) + addr,
                   8);
            n += 8u;
        }
        ma_row += s->crtc[1];
    }
    return (int)n;
}

/* Fill key and the window buffers for the picture s describes. log, when
 * given, is a logged picture of palette events only. Returns 0 when the
 * picture is not one that can be compared. */
/* The model is copied into the key as a whole and keys are compared as
 * bytes, so it must hold no padding. */
_Static_assert(sizeof(bbc_crtc_t) == 40 && offsetof(bbc_crtc_t, origin) == 32,
               "bbc_crtc_t has padding");

static int make_key(const bbc_video_state_t *s, const bbc_vidlog_t *log,
                    bbc_vkey_t *k, uint8_t *win0, uint8_t *win1)
{
    int tele = (s->ula_control & 0x02u) != 0u;

    memset(k, 0, sizeof(*k));
    memcpy(k->crtc, s->crtc, sizeof(k->crtc));
    memcpy(k->palette, s->ula_palette, sizeof(k->palette));
    k->ula_control = s->ula_control;
    k->screen_size_bits = s->screen_size_bits;
    /* ram_high equals ram_low unless the shadow bank is selected. */
    k->split = s->ram_high != s->ram_low;
    if (log != NULL) {
        if (tele || log->count > BBC_VIDEO_KEY_EVENTS) {
            return 0;
        }
        for (unsigned i = 0; i < log->count; i++) {
            if (log->ev[i].kind != BBC_VEV_PALETTE) {
                return 0;
            }
            k->ev[i].cycle = log->ev[i].cycle;
            k->ev[i].kind = log->ev[i].kind;
            k->ev[i].reg = log->ev[i].reg;
            k->ev[i].value = log->ev[i].value;
        }
        k->events = (uint8_t)log->count;
        k->logged = 1;
        k->model = log->model;
        k->model.origin = 0;
        k->model.frame_count = 0;
    }
    if (tele) {
        unsigned flash = 0;

        for (unsigned i = 0; i < 0x400u; i++) {
            uint8_t b = s->ram_high[0x7C00u + i];

            win0[i] = b;
            flash |= (b & 0x7Fu) == 0x08u;
        }
        k->window_len[0] = 0x400u;
        k->flash_codes = (uint8_t)flash;
        k->phase = (uint8_t)((flash && (s->field & 63u) >= 16u) |
                             (phase_bits(s) << 1));
        k->font = s->teletext_font;
        k->font_hash = s->teletext_font != NULL
                           ? row_hash(s->teletext_font,
                                      BBC_VIDEO_TELETEXT_FONT_SIZE)
                           : 0u;
        return 1;
    }
    k->phase = (uint8_t)phase_bits(s);
    {
        unsigned r6 = s->crtc[6] & 0x7Fu;
        unsigned a = (((unsigned)(s->crtc[12] & 0x3Fu) << 8) | s->crtc[13]);
        int n = gather_bitmap(s, a, r6, win0, BBC_VIDEO_WINDOW);

        if (n < 0) {
            return 0;
        }
        k->window_len[0] = (uint32_t)n;
        if (log != NULL && log->model.ma_row != a) {
            n = gather_bitmap(s, log->model.ma_row, r6, win1,
                              BBC_VIDEO_WINDOW);
            if (n < 0) {
                return 0;
            }
            k->window_len[1] = (uint32_t)n;
        }
    }
    return 1;
}

/* Whether two keys differ at most in the parts that row caches track
 * themselves: the phases and the display bytes. */
static int same_shape(const bbc_vkey_t *a, const bbc_vkey_t *b)
{
    bbc_vkey_t x = *a;
    bbc_vkey_t y = *b;

    x.phase = y.phase = 0;
    x.flash_codes = y.flash_codes = 0;
    x.window_len[0] = y.window_len[0] = 0;
    x.window_len[1] = y.window_len[1] = 0;
    return memcmp(&x, &y, sizeof(x)) == 0;
}

/* True when the picture s (and log) matches the one last drawn, so the
 * frame already shows it. Otherwise the key and windows are left in the
 * cache's spare half for commit_key. */
static int unchanged(const bbc_video_state_t *s, const bbc_vidlog_t *log,
                     bbc_vcache_t *c)
{
    uint8_t *spare = c->window[c->cur ^ 1u];
    bbc_vkey_t k;

    if (!make_key(s, log, &k, spare, spare + BBC_VIDEO_WINDOW)) {
        c->valid = 0;
        return 0;
    }
    if (c->valid != 0u && memcmp(&k, &c->key, sizeof(k)) == 0 &&
        acorn_bytes_equal(c->window[c->cur], spare, k.window_len[0]) &&
        acorn_bytes_equal(c->window[c->cur] + BBC_VIDEO_WINDOW,
                          spare + BBC_VIDEO_WINDOW, k.window_len[1])) {
        return 1;
    }
    c->reuse = c->valid != 0u && same_shape(&k, &c->key);
    c->same_phase = c->valid != 0u && k.phase == c->key.phase;
    c->old_len = c->key.window_len[0];
    c->key = k;
    c->cur ^= 1u;
    c->valid = 1;
    return 0;
}

/* Stamp the rows of the text lines drawn that differ from before. */
static void stamp_text_rows(bbc_frame_t *f, uint32_t drawn)
{
    for (unsigned row = 0; row < BBC_VIDEO_TT_ROWS; row++) {
        if ((drawn & (1u << row)) == 0u) {
            continue;
        }
        for (unsigned y = row * TELETEXT_CELL_LINES;
             y < (row + 1u) * TELETEXT_CELL_LINES && y < f->height; y++) {
            uint64_t h = row_hash(f->pixels + (size_t)y * f->width, f->width);

            if (h != f->row_hash[y]) {
                bbc_frame_mark_row(f, y);
            }
            f->row_hash[y] = h;
        }
    }
}

/* Flag the character rows whose display bytes match the last picture's, when
 * that picture was the same but for them. Returns 0 when no row can be kept. */
static int bitmap_unchanged_rows(const bbc_video_state_t *s,
                                 const bbc_frame_t *f, const bbc_vcache_t *c,
                                 uint8_t *skip)
{
    bitmap_mode_t md;
    unsigned chars = s->crtc[1];
    unsigned row_bytes;
    unsigned rows;
    const uint8_t *now = c->window[c->cur];
    const uint8_t *before = c->window[c->cur ^ 1u];

    if (c->valid == 0u || c->reuse == 0u || c->same_phase == 0u ||
        f->hashed == 0u || c->old_len != c->key.window_len[0]) {
        return 0;
    }
    bitmap_mode(s, &md);
    if (chars * md.char_px > BBC_VIDEO_MAX_WIDTH) {
        chars = BBC_VIDEO_MAX_WIDTH / md.char_px;
    }
    row_bytes = chars * 8u;
    if (row_bytes == 0u || c->old_len / row_bytes > 128u) {
        return 0;
    }
    rows = c->old_len / row_bytes;
    memset(skip, 0, 128);
    for (unsigned r = 0; r < rows; r++) {
        skip[r] = (uint8_t)acorn_bytes_equal(now + r * row_bytes,
                                             before + r * row_bytes, row_bytes);
    }
    return 1;
}

/* Stamp the lines of the character rows drawn that differ from before. */
static void stamp_bitmap_rows(bbc_frame_t *f, const uint8_t *skip,
                              unsigned lines)
{

    for (unsigned y = 0; y < f->height; y++) {
        if (skip[(y / lines) & 0x7Fu] == 0u) {
            uint64_t h = row_hash(f->pixels + (size_t)y * f->width, f->width);

            if (h != f->row_hash[y]) {
                bbc_frame_mark_row(f, y);
            }
            f->row_hash[y] = h;
        }
    }
}

void bbc_video_render_cached(const bbc_video_state_t *state, bbc_frame_t *frame)
{
    bbc_frame_geom_t saved;

    if (state == NULL || frame == NULL) {
        return;
    }
    bbc_frame_begin(frame, &saved);
    if (frame->hashed != 0u && unchanged(state, NULL, &frame->cache)) {
        return;
    }
    frame->drawn++;
    if (frame->hashed == 0u) {
        frame->cache.valid = 0;
    }
    if ((state->ula_control & 0x02u) != 0u) {
        bbc_vcache_t *c = &frame->cache;
        uint32_t drawn;

        c->reuse = c->reuse && frame->hashed != 0u;
        drawn = render_teletext(state, frame, c->valid != 0u ? c : NULL);
        if (c->valid == 0u || frame->hashed == 0u ||
            frame->width != saved.width || frame->height != saved.height ||
            frame->teletext != saved.teletext) {
            stamp_rows(frame, &saved);
        } else {
            stamp_text_rows(frame, drawn);
            bbc_frame_end(frame, &saved, 1);
        }
        return;
    }
    {
        bbc_vcache_t *c = &frame->cache;
        uint8_t skip[128];
        int rows = bitmap_unchanged_rows(state, frame, c, skip);

        render_bitmap(state, frame, &c->btab, rows ? skip : NULL);
        if (rows && frame->width == saved.width &&
            frame->height == saved.height &&
            frame->teletext == saved.teletext) {
            stamp_bitmap_rows(frame, skip, (state->crtc[9] & 0x1Fu) + 1u);
            bbc_frame_end(frame, &saved, 1);
        } else {
            stamp_rows(frame, &saved);
        }
    }
}

int bbc_video_render_log_cached(const bbc_vidlog_t *log,
                                const bbc_video_state_t *state,
                                bbc_frame_t *frame)
{
    bbc_frame_geom_t saved;
    bbc_video_state_t ls;

    if (frame == NULL || log == NULL || state == NULL) {
        return 0;
    }
    saved.width = frame->width;
    saved.height = frame->height;
    saved.line_repeat = frame->line_repeat;
    saved.teletext = frame->teletext;
    if (log->exact && !log->overflow && frame->hashed != 0u) {
        ls = *state;
        ls.crtc = log->crtc;
        ls.ula_control = log->ula_control;
        ls.ula_palette = log->palette;
        ls.screen_size_bits = (uint8_t)(log->latch[0] | (log->latch[1] << 1));
        ls.ram_high = log->shadow != 0u ? state->ram_shadow : state->ram_low;
        if (unchanged(&ls, log, &frame->cache)) {
            frame->serial++;
            return 1;
        }
    } else {
        frame->cache.valid = 0;
    }
    if (bbc_video_render_log(log, state, frame) == 0) {
        frame->cache.valid = 0;
        return 0;
    }
    frame->drawn++;
    frame->serial++;
    stamp_rows(frame, &saved);
    return 1;
}

int bbc_frame_row_changed_since(const bbc_frame_t *f, unsigned row,
                                uint32_t serial)
{
    return row >= BBC_VIDEO_MAX_HEIGHT || f->row_serial[row] > serial;
}

int bbc_frame_changed_since(const bbc_frame_t *f, uint32_t serial)
{
    return f->changed_serial > serial || f->geom_serial > serial;
}
