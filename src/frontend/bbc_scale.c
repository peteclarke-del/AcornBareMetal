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

void bbc_scale_plan_scan(bbc_picture_t mode, unsigned src_w, unsigned src_h,
                         unsigned line_repeat, unsigned dst_w, unsigned dst_h,
                         unsigned max_w, bbc_scale_plan_t *plan)
{
    bbc_scale_plan_t whole;

    bbc_scale_plan(mode, src_w, src_h, line_repeat, dst_w, dst_h, max_w, plan);
    if (mode != BBC_PICTURE_STRETCH || plan->out_h == 0u) {
        return;
    }
    bbc_scale_plan(BBC_PICTURE_WHOLE, src_w, src_h, line_repeat, dst_w, dst_h,
                   max_w, &whole);
    if (bbc_scale_scan_drawn(&whole, src_h) &&
        whole.out_h == src_h * whole.lines) {
        plan->lines = whole.lines;
        plan->out_h = whole.out_h;
        plan->y0 = whole.y0;
    }
}

int bbc_scale_scan_drawn(const bbc_scale_plan_t *plan, unsigned src_h)
{
    if (plan->out_h == 0u) {
        return 0;
    }
    if (plan->lines != 0u) {
        return plan->lines * scan_rows(src_h) >= 2u;
    }
    return plan->out_h >= 2u * (src_h / scan_rows(src_h));
}

int bbc_scale_row_dark(const bbc_scale_plan_t *plan, unsigned y,
                       unsigned src_h)
{
    unsigned n;

    if (plan->lines == 0u || !bbc_scale_scan_drawn(plan, src_h)) {
        return 0;
    }
    n = plan->lines * scan_rows(src_h);
    return y % n >= n - n / 2u;
}

unsigned bbc_scale_row_shade(const bbc_scale_plan_t *plan, unsigned y,
                             unsigned src_h, bbc_scanlines_t level)
{
    unsigned scans = src_h / scan_rows(src_h);
    unsigned m = 16u - bbc_scale_level_keep(level);
    uint64_t h = plan->out_h;
    uint64_t q[2];

    if (m == 0u || !bbc_scale_scan_drawn(plan, src_h) || y >= plan->out_h) {
        return 0;
    }
    if (h % scans == 0u) {
        unsigned n = (unsigned)(h / scans);

        return y % n >= n - n / 2u ? m : 0u;
    }
    /* Dark length above a row boundary, in units of 1/(2 * scans) of a row:
     * a scanline is 2h units and its dark half the second h. */
    for (unsigned i = 0; i < 2u; i++) {
        uint64_t p = 2u * (uint64_t)scans * (y + i);
        uint64_t cd = (p / (2u * h)) * h;

        if (p % (2u * h) > h) {
            cd += p % (2u * h) - h;
        }
        q[i] = (cd * m + scans) / (2u * (uint64_t)scans);
    }
    return (unsigned)(q[1] - q[0]);
}

void bbc_scale_shades(const bbc_scale_plan_t *plan, unsigned src_h,
                      bbc_scanlines_t level, uint8_t *shade)
{
    for (unsigned y = 0; y < plan->out_h; y++) {
        shade[y] = (uint8_t)bbc_scale_row_shade(plan, y, src_h, level);
    }
}

unsigned bbc_scale_level_keep(bbc_scanlines_t level)
{
    return level == BBC_SCANLINES_STRONG  ? 6u
           : level == BBC_SCANLINES_LIGHT ? 12u
                                          : 16u;
}

/* keep / 16 of each channel as the sum of the shifts its set bits name: bit 3
 * is 1/2, bit 2 is 1/4, bit 1 is 1/8, bit 0 is 1/16. Each term's mask drops the
 * bits a shift would carry into the next channel, and a clear bit turns its
 * term off, so the loop has no branch. */
void bbc_scale_dim16(uint16_t *dst, const uint16_t *src, unsigned n,
                     unsigned keep)
{
    static const uint16_t m[4] = {0x7BEFu, 0x39E7u, 0x18E3u, 0x0861u};
    uint16_t s0 = (uint16_t)-((keep >> 3) & 1u);
    uint16_t s1 = (uint16_t)-((keep >> 2) & 1u);
    uint16_t s2 = (uint16_t)-((keep >> 1) & 1u);
    uint16_t s3 = (uint16_t)-(keep & 1u);

    for (unsigned i = 0; i < n; i++) {
        unsigned v = src[i];

        dst[i] = (uint16_t)(((v >> 1) & m[0] & s0) + ((v >> 2) & m[1] & s1) +
                            ((v >> 3) & m[2] & s2) + ((v >> 4) & m[3] & s3));
    }
}

void bbc_scale_dim32(uint32_t *dst, const uint32_t *src, unsigned n,
                     unsigned keep)
{
    uint32_t s0 = -((keep >> 3) & 1u) & 0x007F7F7Fu;
    uint32_t s1 = -((keep >> 2) & 1u) & 0x003F3F3Fu;
    uint32_t s2 = -((keep >> 1) & 1u) & 0x001F1F1Fu;
    uint32_t s3 = -(keep & 1u) & 0x000F0F0Fu;

    for (unsigned i = 0; i < n; i++) {
        uint32_t v = src[i];

        dst[i] = (v & 0xFF000000u) + ((v >> 1) & s0) + ((v >> 2) & s1) +
                 ((v >> 3) & s2) + ((v >> 4) & s3);
    }
}
