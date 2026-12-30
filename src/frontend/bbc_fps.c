#include "bbc_fps.h"

#include <string.h>

/* Blank pixels around the text, and between the panel and the picture's
 * corner, before scaling. */
#define PAD 2u
#define MARGIN 4u
#define MAX_PANEL_W 512u

void bbc_fps_reset(bbc_fps_t *fps)
{
    memset(fps, 0, sizeof(*fps));
}

static char *format_whole(char *out, unsigned value)
{
    char digits[8];
    unsigned n = 0;

    if (value > 9999u)
    {
        value = 9999u;
    }
    do
    {
        digits[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u);
    while (n != 0u)
    {
        *out++ = digits[--n];
    }
    *out = '\0';
    return out;
}

static char *format_tenths(char *out, unsigned tenths)
{
    char digits[8];
    unsigned n = 0;
    unsigned whole = tenths / 10u;

    if (tenths > 9999u)
    {
        tenths = 9999u;
        whole = 999u;
    }
    do
    {
        digits[n++] = (char)('0' + whole % 10u);
        whole /= 10u;
    } while (whole != 0u);
    while (n != 0u)
    {
        *out++ = digits[--n];
    }
    *out++ = '.';
    *out++ = (char)('0' + tenths % 10u);
    *out = '\0';
    return out;
}

int bbc_fps_field(bbc_fps_t *fps, uint64_t now_us, int ran, int presented,
                  int late)
{
    uint64_t elapsed;
    uint64_t tenths;
    uint64_t speed;
    char *end;
    char text[BBC_FPS_TEXT_MAX];
    int red;
    int changed;

    if (!fps->started)
    {
        fps->started = 1;
        fps->start_us = now_us;
        fps->presented = 0;
        fps->ran = 0;
        fps->late = 0;
        return 0;
    }
    fps->presented += presented != 0;
    fps->ran += ran > 0 ? (unsigned)ran : 0u;
    fps->late |= late != 0;
    elapsed = now_us - fps->start_us;
    if (elapsed < BBC_FPS_WINDOW_US)
    {
        return 0;
    }
    tenths = ((uint64_t)fps->presented * 10000000u + elapsed / 2u) / elapsed;
    speed = ((uint64_t)fps->ran * 100u * 1000000u /
                 BBC_FPS_FIELDS_PER_SECOND +
             elapsed / 2u) /
            elapsed;
    memcpy(text, "SPD ", 5);
    end = format_whole(text + 4, speed > 9999u ? 9999u : (unsigned)speed);
    memcpy(end, "%  ", 4);
    end = format_tenths(end + 3, tenths > 9999u ? 9999u : (unsigned)tenths);
    memcpy(end, " fps", 5);
    red = fps->late;
    changed = red != fps->red || strcmp(text, fps->text) != 0;
    memcpy(fps->text, text, sizeof(fps->text));
    fps->red = red;
    fps->start_us = now_us;
    fps->presented = 0;
    fps->ran = 0;
    fps->late = 0;
    return changed;
}

static void put(uint8_t *dst, unsigned bytes, uint32_t value)
{
    if (bytes == 1u)
    {
        dst[0] = (uint8_t)value;
    }
    else if (bytes == 2u)
    {
        dst[0] = (uint8_t)value;
        dst[1] = (uint8_t)(value >> 8);
    }
    else
    {
        dst[0] = (uint8_t)value;
        dst[1] = (uint8_t)(value >> 8);
        dst[2] = (uint8_t)(value >> 16);
        dst[3] = (uint8_t)(value >> 24);
    }
}

unsigned bbc_fps_chars(const bbc_fps_t *fps)
{
    unsigned a = (unsigned)strlen(fps->text);
    unsigned b = (unsigned)strlen(fps->text2);

    return a > b ? a : b;
}

unsigned bbc_fps_lines(const bbc_fps_t *fps)
{
    if (fps->text[0] == '\0')
    {
        return 0u;
    }
    return fps->text2[0] != '\0' ? 2u : 1u;
}

int bbc_fps_panel(const bbc_fps_surface_t *surface,
                  const bbc_fps_style_t *style, const bbc_fps_t *fps,
                  unsigned right, unsigned top, bbc_fps_rect_t *rect)
{
    unsigned len = bbc_fps_chars(fps);
    unsigned lines = bbc_fps_lines(fps);
    unsigned scale = style->scale != 0u ? style->scale : 1u;
    unsigned panel_w = (len * style->cell_w + 2u * PAD) * scale;
    unsigned panel_h = (lines * style->cell_h + 2u * PAD) * scale;

    if (lines == 0u || style->glyph == NULL ||
        (surface->bytes != 1u && surface->bytes != 2u &&
         surface->bytes != 4u))
    {
        return 0;
    }
    if (panel_w > MAX_PANEL_W || panel_w + MARGIN * scale > right ||
        top + MARGIN * scale + panel_h > surface->height ||
        right > surface->width)
    {
        return 0;
    }
    rect->x = right - MARGIN * scale - panel_w;
    rect->y = top + MARGIN * scale;
    rect->w = panel_w;
    rect->h = panel_h;
    return 1;
}

void bbc_fps_draw(const bbc_fps_surface_t *surface,
                  const bbc_fps_style_t *style, const bbc_fps_t *fps,
                  unsigned right, unsigned top)
{
    static uint8_t line[MAX_PANEL_W * 4u];
    unsigned scale = style->scale != 0u ? style->scale : 1u;
    bbc_fps_rect_t rect;
    unsigned panel_w;
    unsigned panel_h;
    unsigned x0;
    unsigned y0;
    uint32_t ink = fps->red ? style->ink_late : style->ink;
    /* The clock line, when there is one, goes above the reading. */
    const char *rows[2] = {fps->text2[0] != '\0' ? fps->text2 : fps->text,
                           fps->text};
    unsigned lines = bbc_fps_lines(fps);
    size_t len[2] = {strlen(rows[0]), strlen(rows[1])};

    if (!bbc_fps_panel(surface, style, fps, right, top, &rect))
    {
        return;
    }
    panel_w = rect.w;
    panel_h = rect.h;
    x0 = rect.x;
    y0 = rect.y;
    for (unsigned py = 0; py < panel_h / scale; py++)
    {
        for (unsigned px = 0; px < panel_w / scale; px++)
        {
            uint32_t value = style->paper;

            if (px >= PAD && py >= PAD)
            {
                unsigned row = (py - PAD) / style->cell_h;
                unsigned col = (px - PAD) / style->cell_w;
                if (row < lines && col < len[row] &&
                    style->glyph(style->context, rows[row][col],
                                 (px - PAD) % style->cell_w,
                                 (py - PAD) % style->cell_h))
                {
                    value = ink;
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
                       (size_t)(y0 + py * scale + s) * surface->pitch +
                       (size_t)x0 * surface->bytes,
                   line, (size_t)panel_w * surface->bytes);
        }
    }
}
