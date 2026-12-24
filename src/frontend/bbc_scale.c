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
