#include "bbc_statusbar.h"

#include <string.h>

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

    if (dst_w == 0u || dst_w > BBC_STATUSBAR_MAX_WIDTH || dst_h < h)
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

unsigned bbc_statusbar_ink(uint8_t attr)
{
    switch (attr)
    {
    case BBC_STATUS_ATTR_DIM:
        return 1u;
    case BBC_STATUS_ATTR_ON:
    case BBC_STATUS_ATTR_READ:
        return 2u;
    case BBC_STATUS_ATTR_WRITE:
    case BBC_STATUS_ATTR_WARN:
        return 3u;
    default:
        return 0u;
    }
}

static void put(uint8_t *at, unsigned bytes, uint32_t value)
{
    for (unsigned i = 0; i < bytes; i++)
    {
        at[i] = (uint8_t)(value >> (8u * i));
    }
}

void bbc_statusbar_draw(const bbc_fps_surface_t *surface,
                        const bbc_fps_style_t *style,
                        const bbc_statusbar_colours_t *colours,
                        const bbc_status_cells_t *cells,
                        const bbc_statusbar_layout_t *bar)
{
    static uint8_t line[BBC_STATUSBAR_MAX_WIDTH * 4u];
    unsigned scale = bar->scale != 0u ? bar->scale : 1u;
    unsigned cw = style->cell_w;
    unsigned ch = style->cell_h;
    unsigned strip = BBC_STATUS_COLS * cw * scale;
    unsigned lead;

    if (style->glyph == NULL || cw == 0u || ch == 0u ||
        (surface->bytes != 1u && surface->bytes != 2u &&
         surface->bytes != 4u) ||
        bar->w == 0u || bar->w > BBC_STATUSBAR_MAX_WIDTH || bar->x + bar->w > surface->width ||
        bar->y + bar->h > surface->height)
    {
        return;
    }
    /* A font cell taller than the bar (the Pi's is 19 rows) is cut at the
     * bar's height. */
    lead = bar->w > strip ? (bar->w - strip) / 2u : 0u;
    for (unsigned gy = 0; gy < bar->h / scale; gy++)
    {
        for (unsigned px = 0; px < bar->w; px++)
        {
            put(&line[px * surface->bytes], surface->bytes, colours->paper);
        }
        if (gy < ch)
        {
            for (unsigned px = lead; px < bar->w && px - lead < strip; px++)
            {
                unsigned gx = (px - lead) / scale;
                unsigned col = gx / cw;

                if (style->glyph(style->context, cells->ch[col], gx % cw, gy))
                {
                    put(&line[px * surface->bytes], surface->bytes,
                        colours->ink[cells->attr[col] < BBC_STATUS_ATTR_COUNT
                                         ? cells->attr[col]
                                         : 0u]);
                }
            }
        }
        for (unsigned s = 0; s < scale; s++)
        {
            memcpy(surface->base +
                       (size_t)(bar->y + gy * scale + s) * surface->pitch +
                       (size_t)bar->x * surface->bytes,
                   line, (size_t)bar->w * surface->bytes);
        }
    }
}
