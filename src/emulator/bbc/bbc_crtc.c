#include "bbc_crtc.h"

#include <string.h>

static const uint8_t reg_mask[16] = {
    0xFF, 0xFF, 0xFF, 0xFF, 0x7F, 0x1F, 0x7F, 0x7F,
    0xFF, 0x1F, 0x7F, 0x1F, 0x3F, 0xFF, 0x3F, 0xFF
};

void bbc_crtc_reset(bbc_crtc_t *c, uint64_t cycle)
{
    memset(c, 0, sizeof(*c));
    c->char_cycles = 2;
    c->origin = cycle;
}

void bbc_crtc_write(bbc_crtc_t *c, unsigned reg, uint8_t value)
{
    if (reg < 16)
        c->r[reg] = value & reg_mask[reg];
}

uint8_t bbc_crtc_read(const bbc_crtc_t *c, unsigned reg)
{
    if (reg >= 12 && reg < 18)
        return c->r[reg];
    return 0;
}

uint8_t bbc_crtc_read_clear(bbc_crtc_t *c, unsigned reg)
{
    if (reg == 16 || reg == 17)
        c->lp_full = 0;
    return bbc_crtc_read(c, reg);
}

void bbc_crtc_light_pen(bbc_crtc_t *c, uint16_t ma)
{
    c->r[16] = (uint8_t)((ma >> 8) & 0x3F);
    c->r[17] = (uint8_t)ma;
    c->lp_full = 1;
}

uint8_t bbc_crtc_status(const bbc_crtc_t *c)
{
    return (uint8_t)((c->lp_full ? 0x40u : 0u) | (c->vdispen ? 0u : 0x20u));
}

unsigned bbc_crtc_hsync_start(const bbc_crtc_t *c)
{
    return c->r[2];
}

unsigned bbc_crtc_hsync_width(const bbc_crtc_t *c)
{
    return c->r[3] & 15u;
}

int bbc_crtc_interlace_sync(const bbc_crtc_t *c)
{
    return (c->r[8] & 3) == 1;
}

int bbc_crtc_running(const bbc_crtc_t *c)
{
    return c->r[0] != 0 && c->r[4] != 0;
}

int bbc_crtc_interlace_video(const bbc_crtc_t *c)
{
    return (c->r[8] & 3) == 3;
}

/* Raster that ends a character row: the register value, or half of it when
 * each field carries alternate lines. */
static unsigned row_last_raster(const bbc_crtc_t *c)
{
    return bbc_crtc_interlace_video(c) ? (unsigned)(c->r[9] >> 1) : c->r[9];
}

static int last_line_of_frame(const bbc_crtc_t *c)
{
    if (c->adjust)
        return c->adjust == 1;
    return c->r[5] == 0 && c->vc == c->r[4] && c->sc == row_last_raster(c);
}

/* Interlace sync and video adds half a line to every field, so a field
 * lasts 312.5 lines and the frame 625. */
uint32_t bbc_crtc_line_cycles(const bbc_crtc_t *c)
{
    uint32_t chars = c->r[0] + 1u;

    if (bbc_crtc_interlace_video(c) && last_line_of_frame(c))
        chars += chars >> 1;
    return chars * c->char_cycles;
}

static void start_frame(bbc_crtc_t *c)
{
    c->vc = 0;
    c->sc = 0;
    c->ma = c->ma_row = (uint16_t)((c->r[12] << 8 | c->r[13]) & 0x3FFF);
    c->vdispen = c->r[6] != 0;
    c->line = 0;
    c->frame_count++;
    c->odd_field ^= 1;
}

unsigned bbc_crtc_end_line(bbc_crtc_t *c)
{
    unsigned flags = 0;

    if (c->vsync_left && --c->vsync_left == 0)
        flags |= BBC_CRTC_VSYNC_OFF;
    c->line++;

    if (c->adjust) {
        c->sc = (c->sc + 1) & 31;
        c->ma = c->ma_row;
        if (--c->adjust == 0) {
            start_frame(c);
            flags |= BBC_CRTC_FRAME;
        }
    } else if (c->sc == row_last_raster(c)) {
        unsigned old_vc = c->vc;

        c->ma_row = (uint16_t)((c->ma_row + (c->vdispen ? c->r[1] : 0)) & 0x3FFF);
        c->ma = c->ma_row;
        c->sc = 0;
        c->vc = (c->vc + 1) & 127;
        if (c->vc == c->r[6])
            c->vdispen = 0;
        if (old_vc == c->r[4]) {
            c->vc = 0;
            c->adjust = c->r[5];
            if (!c->adjust) {
                start_frame(c);
                flags |= BBC_CRTC_FRAME;
            }
        }
        if (c->vc == c->r[7]) {
            c->vsync_left = (c->r[3] >> 4) ? (c->r[3] >> 4) : 16;
            flags |= BBC_CRTC_VSYNC_ON;
        }
    } else {
        c->sc = (c->sc + 1) & 31;
        c->ma = c->ma_row;
    }
    return flags;
}

unsigned bbc_crtc_run_to(bbc_crtc_t *c, uint64_t cycle, unsigned stop,
                         bbc_crtc_sink_t sink, void *ctx)
{
    unsigned all = 0;

    if (!bbc_crtc_running(c))
        return 0;
    for (;;) {
        uint32_t len = bbc_crtc_line_cycles(c);
        unsigned f;

        if (c->origin + len > cycle)
            break;
        if (sink)
            sink(ctx, c, c->origin, len);
        f = bbc_crtc_end_line(c);
        c->origin += len;
        all |= f;
        if (f & stop)
            break;
    }
    return all;
}
