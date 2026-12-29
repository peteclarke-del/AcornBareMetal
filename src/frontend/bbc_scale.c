#include "bbc_scale.h"

#include "bbc_video.h"

static unsigned at_least_one(unsigned v)
{
    return v == 0u ? 1u : v;
}

void bbc_scale_plan(bbc_picture_t mode, unsigned src_w, unsigned src_h,
                    unsigned line_repeat, unsigned dst_w, unsigned dst_h,
                    unsigned max_w, bbc_scale_plan_t *plan)
{
    unsigned sx;
    unsigned sy;

    plan->out_w = plan->out_h = plan->x0 = plan->y0 = 0u;
    plan->scale_x = plan->lines = 0u;
    if (src_w == 0u || src_h == 0u || dst_w == 0u || dst_h == 0u ||
        max_w == 0u) {
        return;
    }
    line_repeat = at_least_one(line_repeat);
    if (mode == BBC_PICTURE_STRETCH) {
        plan->out_w = dst_w < max_w ? dst_w : max_w;
        plan->out_h = dst_h;
    } else {
        if (mode == BBC_PICTURE_WHOLE) {
            sx = at_least_one(dst_w / src_w);
            sy = at_least_one(dst_h / (src_h * line_repeat));
        } else {
            sx = dst_w / BBC_VIDEO_MAX_WIDTH;
            sy = dst_h / BBC_VIDEO_MAX_HEIGHT;
            sx = at_least_one(sx < sy ? sx : sy);
            sy = sx;
        }
        plan->scale_x = sx;
        plan->lines = line_repeat * sy;
        plan->out_w = src_w * sx;
        plan->out_h = src_h * plan->lines;
        if (plan->out_w > dst_w) {
            plan->out_w = dst_w;
        }
        if (plan->out_w > max_w) {
            plan->out_w = max_w;
        }
        if (plan->out_h > dst_h) {
            plan->out_h = dst_h;
        }
    }
    plan->x0 = (dst_w - plan->out_w) / 2u;
    plan->y0 = (dst_h - plan->out_h) / 2u;
}

void bbc_scale_xmap(uint16_t *map, unsigned out_w, unsigned src_w)
{
    for (unsigned x = 0; x < out_w; x++) {
        map[x] = (uint16_t)((uint64_t)x * src_w / out_w);
    }
}

unsigned bbc_scale_srcrow(const bbc_scale_plan_t *plan, unsigned y,
                          unsigned src_h)
{
    return (unsigned)((uint64_t)y * src_h / plan->out_h);
}

/* Source scanlines in the frame, and source rows to each. A frame taller than
 * one field holds two rows for each scanline. */
static unsigned scan_rows(unsigned src_h)
{
    return src_h > BBC_VIDEO_MAX_HEIGHT / 2u ? 2u : 1u;
}

int bbc_scale_scan_drawn(const bbc_scale_plan_t *plan, unsigned src_h)
{
    unsigned scan_h = src_h / scan_rows(src_h);

    if (plan->out_h == 0u || scan_h == 0u) {
        return 0;
    }
    if (plan->lines != 0u) {
        return plan->lines * scan_rows(src_h) >= 2u;
    }
    return plan->out_h / scan_h >= 2u;
}

int bbc_scale_row_dark(const bbc_scale_plan_t *plan, unsigned y,
                       unsigned src_h)
{
    unsigned per = scan_rows(src_h);
    unsigned scan_h = src_h / per;
    unsigned s;
    unsigned end;
    unsigned k;

    if (!bbc_scale_scan_drawn(plan, src_h)) {
        return 0;
    }
    if (plan->lines != 0u) {
        unsigned n = plan->lines * per;

        return y % n >= n - n / 2u;
    }
    /* The scanline this row shows owns rows [start, end); its last k / 2 are
     * dark. */
    s = y * scan_h / plan->out_h;
    end = ((s + 1u) * plan->out_h + scan_h - 1u) / scan_h;
    k = end - (s * plan->out_h + scan_h - 1u) / scan_h;
    return y >= end - k / 2u;
}

/* Light keeps 1/2 + 1/4 of each channel, strong 1/4 + 1/8. The masks keep
 * the bits a shift would carry into the next channel out of it. */
void bbc_scale_dim16(uint16_t *dst, const uint16_t *src, unsigned n,
                     bbc_scanlines_t level)
{
    if (level == BBC_SCANLINES_STRONG) {
        for (unsigned i = 0; i < n; i++) {
            dst[i] = (uint16_t)(((src[i] >> 2) & 0x39E7u) +
                                ((src[i] >> 3) & 0x18E3u));
        }
    } else {
        for (unsigned i = 0; i < n; i++) {
            dst[i] = (uint16_t)(((src[i] >> 1) & 0x7BEFu) +
                                ((src[i] >> 2) & 0x39E7u));
        }
    }
}

void bbc_scale_dim32(uint32_t *dst, const uint32_t *src, unsigned n,
                     bbc_scanlines_t level)
{
    if (level == BBC_SCANLINES_STRONG) {
        for (unsigned i = 0; i < n; i++) {
            dst[i] = (src[i] & 0xFF000000u) +
                     ((src[i] >> 2) & 0x003F3F3Fu) +
                     ((src[i] >> 3) & 0x001F1F1Fu);
        }
    } else {
        for (unsigned i = 0; i < n; i++) {
            dst[i] = (src[i] & 0xFF000000u) +
                     ((src[i] >> 1) & 0x007F7F7Fu) +
                     ((src[i] >> 2) & 0x003F3F3Fu);
        }
    }
}
