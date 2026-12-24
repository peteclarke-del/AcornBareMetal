#include "bbc_toast.h"

#include <string.h>

#define PAD 2u
#define MARGIN 4u
#define MAX_WIDTH 4096u

int bbc_toast_rect(const bbc_fps_surface_t *surface,
                   const bbc_fps_style_t *style, const char *text,
                   unsigned left, unsigned right, unsigned bottom,
                   bbc_fps_rect_t *rect)
{
    unsigned scale = style->scale != 0u ? style->scale : 1u;
    unsigned len = (unsigned)strlen(text);
    unsigned avail;
    unsigned cols;
    unsigned w;
    unsigned h = (style->cell_h + 2u * PAD) * scale;

    if (len == 0u || style->glyph == NULL || style->cell_w == 0u ||
        (surface->bytes != 1u && surface->bytes != 2u &&
         surface->bytes != 4u) ||
        right > surface->width || left >= right || bottom > surface->height ||
        bottom < h + MARGIN * scale)
    {
        return 0;
    }
    avail = right - left;
    if (avail > MAX_WIDTH)
    {
        avail = MAX_WIDTH;
    }
    if (avail <= 2u * PAD * scale)
    {
        return 0;
    }
    cols = (avail / scale - 2u * PAD) / style->cell_w;
    if (cols == 0u)
    {
        return 0;
    }
    if (cols > len)
    {
        cols = len;
    }
    w = (cols * style->cell_w + 2u * PAD) * scale;
    rect->x = left + (right - left - w) / 2u;
    rect->y = bottom - MARGIN * scale - h;
    rect->w = w;
    rect->h = h;
    return 1;
}

static void put(uint8_t *at, unsigned bytes, uint32_t value)
{
    for (unsigned i = 0; i < bytes; i++)
    {
        at[i] = (uint8_t)(value >> (8u * i));
    }
}

void bbc_toast_draw(const bbc_fps_surface_t *surface,
                    const bbc_fps_style_t *style, const char *text,
                    unsigned left, unsigned right, unsigned bottom)
{
    static uint8_t line[MAX_WIDTH * 4u];
    unsigned scale = style->scale != 0u ? style->scale : 1u;
    bbc_fps_rect_t rect;
    unsigned cols;

    if (!bbc_toast_rect(surface, style, text, left, right, bottom, &rect))
    {
        return;
    }
    cols = (rect.w / scale - 2u * PAD) / style->cell_w;
    for (unsigned py = 0; py < rect.h / scale; py++)
    {
        for (unsigned px = 0; px < rect.w / scale; px++)
        {
            uint32_t value = style->paper;

            if (px >= PAD && py >= PAD && py < PAD + style->cell_h &&
                px < PAD + cols * style->cell_w)
            {
                unsigned col = (px - PAD) / style->cell_w;

                if (style->glyph(style->context, text[col],
                                 (px - PAD) % style->cell_w, py - PAD))
                {
                    value = style->ink;
                }
            }
            for (unsigned s = 0; s < scale; s++)
            {
                put(&line[(px * scale + s) * surface->bytes], surface->bytes,
                    value);
            }
        }
        for (unsigned s = 0; s < scale; s++)
        {
            memcpy(surface->base +
                       (size_t)(rect.y + py * scale + s) * surface->pitch +
                       (size_t)rect.x * surface->bytes,
                   line, (size_t)rect.w * surface->bytes);
        }
    }
}
