#include "bbc_layout.h"

#include <string.h>

int bbc_layout_meets(const bbc_fps_rect_t *a, const bbc_fps_rect_t *b)
{
    return a->w != 0u && a->h != 0u && b->w != 0u && b->h != 0u &&
           a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h &&
           b->y < a->y + a->h;
}

static void place_counter(unsigned dst_w, const bbc_fps_rect_t *pic,
                          unsigned w, unsigned h, bbc_layout_t *out)
{
    unsigned right = pic->x + pic->w;

    if (h == 0u || w == 0u)
    {
        return;
    }
    if (dst_w - right >= w && out->surround.h >= h)
    {
        /* Beside the picture, top of the screen. */
        out->counter.x = dst_w - w;
        out->counter.y = 0u;
    }
    else if (pic->y >= h && pic->w >= w)
    {
        /* Above the picture, on its right edge. */
        out->counter.x = right - w;
        out->counter.y = 0u;
    }
    else
    {
        /* Over the picture's top right corner. */
        out->counter.x = pic->w >= w ? right - w : pic->x;
        out->counter.y = pic->y;
        out->counter_over_picture = 1u;
    }
    out->counter.w = w;
    out->counter.h = h;
}

static void place_notice(const bbc_fps_rect_t *pic, unsigned floor_y,
                         unsigned h, bbc_layout_t *out)
{
    unsigned bottom = pic->y + pic->h;

    if (h == 0u || pic->w == 0u)
    {
        return;
    }
    out->notice.x = pic->x;
    out->notice.w = pic->w;
    out->notice.h = h;
    if (floor_y >= bottom && floor_y - bottom >= h)
    {
        /* Below the picture, just above the bar. */
        out->notice.y = floor_y - h;
    }
    else if (pic->y >= h &&
             (out->notice.y = pic->y - h, !bbc_layout_meets(&out->notice,
                                                            &out->counter)))
    {
        /* Above the picture, when the counter is not there. */
    }
    else
    {
        /* Over the picture's bottom rows, never the bar. */
        unsigned top = floor_y < bottom ? floor_y : bottom;

        out->notice.y = top >= pic->y + h ? top - h : pic->y;
        out->notice_over_picture = 1u;
    }
}

void bbc_layout_make(unsigned dst_w, unsigned dst_h,
                     const bbc_scale_plan_t *plan,
                     const bbc_statusbar_layout_t *bar, unsigned counter_w,
                     unsigned counter_h, unsigned notice_h,
                     bbc_layout_t *out)
{
    unsigned floor_y = dst_h;

    memset(out, 0, sizeof(*out));
    out->surround.w = dst_w;
    out->surround.h = dst_h;
    out->picture.x = plan->x0;
    out->picture.y = plan->y0;
    out->picture.w = plan->out_w;
    out->picture.h = plan->out_h;
    if (bar != NULL && bar->h != 0u)
    {
        out->bar.x = bar->x;
        out->bar.y = bar->y;
        out->bar.w = bar->w;
        out->bar.h = bar->h;
        floor_y = bar->y;
    }
    place_counter(dst_w, &out->picture, counter_w, counter_h, out);
    place_notice(&out->picture, floor_y, notice_h, out);
}

void bbc_layout_counter_slot(unsigned chars, unsigned cell_w, unsigned cell_h,
                             unsigned scale, unsigned *w, unsigned *h)
{
    unsigned sc = scale != 0u ? scale : 1u;

    *w = (chars * cell_w + 4u) * sc + 4u * sc;
    *h = (cell_h + 4u) * sc + 4u * sc;
}

unsigned bbc_layout_notice_slot(unsigned cell_h, unsigned scale)
{
    unsigned w;
    unsigned h;

    bbc_layout_counter_slot(0u, 0u, cell_h, scale, &w, &h);
    return h;
}
