#include "boot_screen.h"

#include "bbc_owl.h"

#include <circle/chargenerator.h>
#include <circle/screen.h>
#include <circle/bcmframebuffer.h>
#include <circle/sched/scheduler.h>
#include <circle/timer.h>

#include <stddef.h>
#include <stdint.h>

#define INK_OWL 0xE8C878u
#define INK_STATUS 0xC0C0C0u
#define STATUS_GAP 2 /* blank rows between the owl and the status line */
#define STATUS_MAX 120

static CBcmFrameBuffer *s_fb;
static CCharGenerator s_font;
static unsigned s_scale;
static unsigned s_x0;
static unsigned s_y0;
static unsigned s_status_y;
static unsigned s_cols; /* characters that fit across the screen */
static int s_active;
static uint64_t s_shown; /* clock ticks when the owl went up */

static uint32_t pack(uint32_t rgb, unsigned depth)
{
    uint32_t r = (rgb >> 16) & 0xFFu;
    uint32_t g = (rgb >> 8) & 0xFFu;
    uint32_t b = rgb & 0xFFu;

    return depth == 16u ? ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
                        : 0xFF000000u | rgb;
}

static void fill(unsigned x, unsigned y, unsigned w, unsigned h, uint32_t value)
{
    unsigned depth = s_fb->GetDepth();
    unsigned bytes = depth / 8u;
    uint8_t *base = (uint8_t *)(uintptr_t)s_fb->GetBuffer();
    unsigned pitch = s_fb->GetPitch();

    for (unsigned row = 0; row < h; row++) {
        uint8_t *at = base + (size_t)(y + row) * pitch + (size_t)x * bytes;

        for (unsigned col = 0; col < w; col++) {
            if (bytes == 2u) {
                ((uint16_t *)at)[col] = (uint16_t)value;
            } else {
                ((uint32_t *)at)[col] = value;
            }
        }
    }
}

/* One character cell at cell (col, row) of the text grid, whose top left
 * is (x0, y0), in whole-scale pixels. */
static void put_char(unsigned x0, unsigned y0, unsigned col, unsigned row,
                     char c, uint32_t value)
{
    unsigned cw = s_font.GetCharWidth();
    unsigned ch = s_font.GetCharHeight();

    for (unsigned y = 0; y < ch; y++) {
        unsigned line = s_font.GetPixelLine(c, y);

        for (unsigned x = 0; x < cw; x++) {
            if (s_font.GetPixel(x, line)) {
                fill(x0 + (col * cw + x) * s_scale,
                     y0 + (row * ch + y) * s_scale, s_scale, s_scale, value);
            }
        }
    }
}

static void draw_status(const char *text)
{
    unsigned depth = s_fb->GetDepth();
    unsigned ch = s_font.GetCharHeight();
    unsigned width = s_fb->GetWidth();
    size_t n = 0;
    unsigned col0;

    while (text[n] != '\0' && text[n] != '\n' && text[n] != '\r') {
        n++;
    }
    if (n > s_cols) {
        n = s_cols;
    }
    fill(0, s_status_y, width, ch * s_scale, pack(0u, depth));
    col0 = (s_cols - (unsigned)n) / 2u;
    for (size_t i = 0; i < n; i++) {
        put_char(0, s_status_y, col0 + (unsigned)i, 0, text[i],
                 pack(INK_STATUS, depth));
    }
}

/* An ink at shade quarters of its brightness. */
static uint32_t shade(uint32_t rgb, unsigned quarters)
{
    uint32_t r = ((rgb >> 16) & 0xFFu) * quarters / BBC_OWL_SHADES;
    uint32_t g = ((rgb >> 8) & 0xFFu) * quarters / BBC_OWL_SHADES;
    uint32_t b = (rgb & 0xFFu) * quarters / BBC_OWL_SHADES;

    return (r << 16) | (g << 8) | b;
}

void bbc_boot_show(CScreenDevice *screen)
{
    CBcmFrameBuffer *fb = screen != nullptr ? screen->GetFrameBuffer() : nullptr;
    unsigned depth;
    unsigned width;
    unsigned height;
    unsigned cw = s_font.GetCharWidth();
    unsigned ch = s_font.GetCharHeight();
    unsigned owl_w = (unsigned)bbc_owl_width();
    unsigned owl_h = (unsigned)bbc_owl_height();
    unsigned status = (STATUS_GAP + 1u) * ch;
    unsigned cell; /* an owl cell is this wide and twice as tall */

    if (fb == nullptr) {
        return;
    }
    depth = fb->GetDepth();
    width = fb->GetWidth();
    height = fb->GetHeight();
    if ((depth != 16u && depth != 32u) || width < cw || height <= status) {
        return;
    }
    cell = width / owl_w;
    if ((height - status) / (2u * owl_h) < cell) {
        cell = (height - status) / (2u * owl_h);
    }
    if (cell < 2u) {
        return;
    }
    s_fb = fb;
    s_scale = 1u;
    s_cols = width / cw;
    s_x0 = (width - owl_w * cell) / 2u;
    s_y0 = (height - owl_h * 2u * cell - status) / 2u;
    s_status_y = s_y0 + owl_h * 2u * cell + STATUS_GAP * ch;
    fill(0, 0, width, height, pack(0u, depth));
    for (int row = 0; row < (int)owl_h; row++) {
        const char *line = bbc_owl_line(row);

        for (int col = 0; col < (int)owl_w; col++) {
            if (line[col] >= '1' && line[col] <= '0' + BBC_OWL_SHADES) {
                fill(s_x0 + (unsigned)col * cell,
                     s_y0 + (unsigned)row * 2u * cell, cell, 2u * cell,
                     pack(shade(INK_OWL, (unsigned)(line[col] - '0')), depth));
            }
        }
    }
    s_active = 1;
    s_shown = CTimer::GetClockTicks64();
    draw_status("Starting");
}

void bbc_boot_status(const char *text)
{
    if (s_active && text != nullptr) {
        draw_status(text);
    }
}

void bbc_boot_hold(unsigned ms)
{
    uint64_t until = s_shown + (uint64_t)ms * (CLOCKHZ / 1000u);

    while (s_active && CTimer::GetClockTicks64() < until) {
        CScheduler::Get()->MsSleep(20);
    }
}

int bbc_boot_active(void)
{
    return s_active;
}

void bbc_boot_end(void)
{
    if (!s_active) {
        return;
    }
    s_active = 0;
    fill(0, 0, s_fb->GetWidth(), s_fb->GetHeight(), pack(0u, s_fb->GetDepth()));
}
