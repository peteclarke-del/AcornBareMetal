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

/* Painting -----------------------------------------------------------------*/

typedef struct
{
    const bbc_fps_surface_t *surface;
    const bbc_fps_style_t *style;
    const bbc_statusbar_inks_t *colours;
    const bbc_statusbar_layout_t *bar;
    unsigned scale;
} painter_t;

/* A rectangle in bar pixels (x from the bar's left, y from its top), cut at
 * the bar's edge. */
static void fill(const painter_t *p, unsigned x, unsigned y, unsigned w,
                 unsigned h, uint32_t colour)
{
    const bbc_fps_surface_t *s = p->surface;

    if (x >= p->bar->w || y >= p->bar->h)
    {
        return;
    }
    w = w < p->bar->w - x ? w : p->bar->w - x;
    h = h < p->bar->h - y ? h : p->bar->h - y;
    for (unsigned row = 0; row < h; row++)
    {
        uint8_t *at = s->base + (size_t)(p->bar->y + y + row) * s->pitch +
                      (size_t)(p->bar->x + x) * s->bytes;

        for (unsigned col = 0; col < w; col++)
        {
            put(at + col * s->bytes, s->bytes, colour);
        }
    }
}

/* The same in glyph pixels, each made scale by scale. */
static void fillg(const painter_t *p, unsigned gx, unsigned gy, unsigned gw,
                  unsigned gh, uint32_t colour)
{
    fill(p, gx * p->scale, gy * p->scale, gw * p->scale, gh * p->scale, colour);
}

/* A square drawn solid when lit, as an outline when not. */
static void square(const painter_t *p, unsigned gx, unsigned gy, unsigned size,
                   int lit, uint32_t colour)
{
    if (lit)
    {
        fillg(p, gx, gy, size, size, colour);
        return;
    }
    fillg(p, gx, gy, size, 1u, p->colours->dim);
    fillg(p, gx, gy + size - 1u, size, 1u, p->colours->dim);
    fillg(p, gx, gy, 1u, size, p->colours->dim);
    fillg(p, gx + size - 1u, gy, 1u, size, p->colours->dim);
}

/* Rows of text start two glyph pixels down, so the lamps and the text sit
 * in the middle of the bar. */
#define TEXT_TOP 2u

static void text(const painter_t *p, unsigned gx, const char *s, uint32_t colour)
{
    const bbc_fps_style_t *st = p->style;

    for (; *s != '\0'; s++, gx += st->cell_w)
    {
        for (unsigned y = 0; y < st->cell_h; y++)
        {
            for (unsigned x = 0; x < st->cell_w; x++)
            {
                if (st->glyph(st->context, *s, x, y))
                {
                    fillg(p, gx + x, TEXT_TOP + y, 1u, 1u, colour);
                }
            }
        }
    }
}

static uint32_t legend_colour(const painter_t *p, const bbc_status_item_t *it)
{
    return it->attr == BBC_STATUS_ATTR_DIM    ? p->colours->dim
           : it->attr == BBC_STATUS_ATTR_WARN ? p->colours->warn
                                              : p->colours->text;
}

/* A lamp two cells wide and half a cell high, its corners cut. Lit it is
 * solid; off it is an outline. */
static void lamp(const painter_t *p, unsigned gx, unsigned led)
{
    const bbc_fps_style_t *st = p->style;
    unsigned w = BBC_ITEM_LED_CELLS * st->cell_w - 4u;
    unsigned h = st->cell_h / 2u;
    unsigned y = (p->bar->h / p->scale - h) / 2u;
    uint32_t colour = p->colours->led[led];

    gx += 2u;
    if (led == BBC_LED_OFF)
    {
        fillg(p, gx + 1u, y, w - 2u, 1u, p->colours->dim);
        fillg(p, gx + 1u, y + h - 1u, w - 2u, 1u, p->colours->dim);
        fillg(p, gx, y + 1u, 1u, h - 2u, p->colours->dim);
        fillg(p, gx + w - 1u, y + 1u, 1u, h - 2u, p->colours->dim);
        return;
    }
    fillg(p, gx + 1u, y, w - 2u, h, colour);
    fillg(p, gx, y + 1u, w, h - 2u, colour);
}

/* Four direction squares in a cross and the fire button beside it. */
static void stick(const painter_t *p, unsigned gx, unsigned bits)
{
    const bbc_fps_style_t *st = p->style;
    unsigned s = st->cell_h / 4u;
    unsigned cross = 3u * s + 2u;
    unsigned top = (p->bar->h / p->scale - cross) / 2u;

    square(p, gx + s + 1u, top, s, (bits & BBC_STATUS_JOY_UP) != 0u,
           p->colours->led[BBC_LED_GREEN]);
    square(p, gx, top + s + 1u, s, (bits & BBC_STATUS_JOY_LEFT) != 0u,
           p->colours->led[BBC_LED_GREEN]);
    square(p, gx + 2u * (s + 1u), top + s + 1u, s,
           (bits & BBC_STATUS_JOY_RIGHT) != 0u, p->colours->led[BBC_LED_GREEN]);
    square(p, gx + s + 1u, top + 2u * (s + 1u), s,
           (bits & BBC_STATUS_JOY_DOWN) != 0u, p->colours->led[BBC_LED_GREEN]);
    square(p, gx + cross + 4u, top + s / 2u + 1u, 2u * s,
           (bits & BBC_STATUS_JOY_FIRE) != 0u, p->colours->led[BBC_LED_RED]);
}

static void clear_item(const painter_t *p, const bbc_status_item_t *it)
{
    unsigned cell = p->style->cell_w * p->scale;

    fill(p, it->x * cell, 0u, it->w * cell, p->bar->h, p->colours->paper);
}

static void paint_item(const painter_t *p, const bbc_status_item_t *it)
{
    unsigned cw = p->style->cell_w;
    unsigned gx = it->x * cw;

    clear_item(p, it);
    switch (it->kind)
    {
    case BBC_ITEM_LED:
        lamp(p, gx, it->led < BBC_LED_COUNT ? it->led : BBC_LED_OFF);
        text(p, gx + (BBC_ITEM_LED_CELLS + 1u) * cw, it->text,
             legend_colour(p, it));
        break;
    case BBC_ITEM_STICK:
        text(p, gx, it->text, legend_colour(p, it));
        stick(p, gx + ((unsigned)strlen(it->text) + 1u) * cw, it->stick);
        break;
    default:
        text(p, gx, it->text, legend_colour(p, it));
        break;
    }
}

static int listed(const bbc_status_items_t *list, const bbc_status_item_t *it)
{
    for (unsigned i = 0; i < list->count; i++)
    {
        if (bbc_status_item_equal(&list->item[i], it))
        {
            return 1;
        }
    }
    return 0;
}

unsigned bbc_statusbar_cells(const bbc_statusbar_layout_t *bar,
                             const bbc_fps_style_t *style)
{
    unsigned cell = style->cell_w * (bar->scale != 0u ? bar->scale : 1u);

    return cell != 0u ? bar->w / cell : 0u;
}

void bbc_statusbar_paint(const bbc_fps_surface_t *surface,
                         const bbc_fps_style_t *style,
                         const bbc_statusbar_inks_t *colours,
                         const bbc_status_items_t *items,
                         const bbc_status_items_t *drawn,
                         const bbc_statusbar_layout_t *bar)
{
    painter_t p = {surface, style, colours, bar,
                   bar->scale != 0u ? bar->scale : 1u};

    if (style->glyph == NULL || style->cell_w == 0u || style->cell_h == 0u ||
        (surface->bytes != 1u && surface->bytes != 2u && surface->bytes != 4u) ||
        bar->w == 0u || bar->h == 0u || bar->x + bar->w > surface->width ||
        bar->y + bar->h > surface->height)
    {
        return;
    }
    if (drawn == NULL)
    {
        fill(&p, 0u, 0u, bar->w, bar->h, colours->paper);
    }
    else
    {
        for (unsigned i = 0; i < drawn->count; i++)
        {
            if (!listed(items, &drawn->item[i]))
            {
                clear_item(&p, &drawn->item[i]);
            }
        }
    }
    for (unsigned i = 0; i < items->count; i++)
    {
        if (drawn == NULL || !listed(drawn, &items->item[i]))
        {
            paint_item(&p, &items->item[i]);
        }
    }
}
