#include "bbc_statusbar.h"

unsigned bbc_statusbar_scale(unsigned dst_w)
{
    return dst_w >= BBC_STATUSBAR_WIDE ? 2u : 1u;
}

int bbc_statusbar_layout(unsigned dst_w, unsigned dst_h,
                         bbc_scale_plan_t *plan, bbc_statusbar_layout_t *out)
{
    unsigned scale = bbc_statusbar_scale(dst_w);
    unsigned h = BBC_STATUSBAR_GLYPH_H * scale;
    unsigned bottom;

    if (dst_w == 0u || dst_h < h)
    {
        return 0;
    }
    out->x = 0u;
    out->y = dst_h - h;
    out->w = dst_w;
    out->h = h;
    out->scale = scale;
    out->overlap = 0u;
    bottom = plan->y0 + plan->out_h;
    if (plan->out_h != 0u && bottom > out->y)
    {
        unsigned over = bottom - out->y;
        unsigned up = plan->y0 < over ? plan->y0 : over;

        plan->y0 -= up;
        out->overlap = over - up;
    }
    return 1;
}
