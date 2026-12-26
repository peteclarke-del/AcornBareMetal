/* Acorn Electron ULA registers and line drawer.
 *
 * The register map, palette decode, screen address counter and mode tables
 * follow the MAME Electron driver, electron_ula.cpp.
 * Copyright Wilbert Pol and Nigel Barnes, BSD-3-Clause. */

#include "elk_ula.h"

#include <string.h>

static const uint16_t k_mode_size[8] = {0x5000, 0x5000, 0x5000, 0x4000,
                                        0x2800, 0x2800, 0x2000, 0x2000};
static const uint16_t k_mode_lines[8] = {256, 256, 256, 250, 256, 256, 250, 250};
static const uint8_t k_mode_row_lines[8] = {8, 8, 8, 10, 8, 8, 10, 10};
static const uint8_t k_mode_bpp[8] = {1, 2, 4, 1, 1, 2, 1, 1};

unsigned elk_mode_size(unsigned mode)
{
    return k_mode_size[mode & 7u];
}

unsigned elk_mode_lines(unsigned mode)
{
    return k_mode_lines[mode & 7u];
}

unsigned elk_mode_row_lines(unsigned mode)
{
    return k_mode_row_lines[mode & 7u];
}

unsigned elk_mode_bytes(unsigned mode)
{
    return (mode & 4u) != 0u ? 40u : 80u;
}

/* Rebuild the 16 pens of palette register pair 'pair' (0 to 3). Each pair
 * holds the colours of four logical colours; the pairs interleave as the
 * pens 0/2/8/10, 4/6/12/14, 5/7/13/15 and 1/3/9/11. */
static void update_pens(elk_ula_t *u, unsigned pair)
{
    static const uint8_t base[4] = {0, 4, 5, 1};
    const uint8_t hi = u->palette[pair * 2u];
    const uint8_t lo = u->palette[pair * 2u + 1u];
    const unsigned b = base[pair];

#define BITV(v, n) (((v) >> (n)) & 1u)
#define RGB(r, g, bl) (uint8_t)((r) | ((g) << 1) | ((bl) << 2))
    u->pen[b + 0] = RGB(BITV(lo, 0), BITV(lo, 4), BITV(hi, 4));
    u->pen[b + 2] = RGB(BITV(lo, 1), BITV(lo, 5), BITV(hi, 5));
    u->pen[b + 8] = RGB(BITV(lo, 2), BITV(hi, 2), BITV(hi, 6));
    u->pen[b + 10] = RGB(BITV(lo, 3), BITV(hi, 3), BITV(hi, 7));
#undef RGB
#undef BITV
}

void elk_ula_reset(elk_ula_t *u, int cold)
{
    if (cold != 0)
    {
        memset(u, 0, sizeof(*u));
        u->status = ELK_INT_POWER_ON;
        for (unsigned p = 0; p < 4; p++)
        {
            update_pens(u, p);
        }
    }
    u->enable = 0;
    u->status &= (uint8_t)~(ELK_INT_IRQ | ELK_INT_DISPLAY_END | ELK_INT_RTC |
                            ELK_INT_RECEIVE_FULL | ELK_INT_TRANSMIT_EMPTY |
                            ELK_INT_HIGH_TONE);
    u->comms = 0;
    u->mode = 0;
    u->motor = 0;
    u->caps_led = 0;
    u->start = 0x3000;
    u->addr = 0x3000;
    u->ra = 0;
}

static void update_irq(elk_ula_t *u)
{
    if ((u->status & u->enable & 0x7Cu) != 0u)
    {
        u->status |= ELK_INT_IRQ;
    }
    else
    {
        u->status &= (uint8_t)~ELK_INT_IRQ;
    }
}

uint8_t elk_ula_read_status(elk_ula_t *u)
{
    uint8_t v = (uint8_t)(0x80u | u->status);

    u->status &= (uint8_t)~ELK_INT_POWER_ON;
    return v;
}

void elk_ula_raise(elk_ula_t *u, uint8_t mask)
{
    u->status |= mask;
    update_irq(u);
}

int elk_ula_irq(const elk_ula_t *u)
{
    return (u->status & ELK_INT_IRQ) != 0u;
}

int elk_ula_write(elk_ula_t *u, unsigned reg, uint8_t v)
{
    switch (reg & 15u)
    {
    case 0:
        u->enable = v;
        update_irq(u);
        break;
    case 2:
        u->start = (uint16_t)((u->start & 0x7E00u) | ((v & 0xE0u) << 1));
        break;
    case 3:
        u->start = (uint16_t)((u->start & 0x01FFu) | ((v & 0x3Fu) << 9));
        break;
    case 4:
        u->status &= (uint8_t)~ELK_INT_TRANSMIT_EMPTY;
        u->tape_byte = v;
        update_irq(u);
        break;
    case 5:
        /* With a keyboard or BASIC page selected only pages 8 to 15 can be
         * chosen: a write with bit 3 clear leaves the page alone. */
        if ((u->rompage & 0x0Cu) != 0x08u || (v & 0x08u) != 0u)
        {
            u->rompage = v & 0x0Fu;
        }
        if ((v & 0x10u) != 0u)
        {
            u->status &= (uint8_t)~ELK_INT_DISPLAY_END;
        }
        if ((v & 0x20u) != 0u)
        {
            u->status &= (uint8_t)~ELK_INT_RTC;
        }
        if ((v & 0x40u) != 0u)
        {
            u->status &= (uint8_t)~ELK_INT_HIGH_TONE;
        }
        update_irq(u);
        return 1;
    case 6:
        u->divider = v;
        return 1;
    case 7:
        u->comms = (v >> 1) & 3u;
        u->mode = (v >> 3) & 7u;
        u->motor = (v >> 6) & 1u;
        u->caps_led = (v >> 7) & 1u;
        if (u->comms == ELK_COMMS_CASSETTE_OUT)
        {
            /* Entering cassette output raises receive full, which games
             * such as Southern Belle rely on. */
            u->status |= ELK_INT_RECEIVE_FULL;
            update_irq(u);
        }
        return 1;
    default:
        if (reg >= 8u)
        {
            u->palette[reg & 7u] = (uint8_t)~v;
            update_pens(u, (reg & 6u) >> 1);
        }
        break;
    }
    return 0;
}

void elk_ula_field_start(elk_ula_t *u)
{
    u->addr = u->start;
    u->ra = 0;
}

/* Pixels one screen byte spans: 8 in the 80 byte modes, 16 in the 40 byte
 * modes. */
static unsigned byte_pixels(unsigned mode)
{
    return ELK_LINE_PIXELS / elk_mode_bytes(mode);
}

void elk_ula_draw_span(elk_ula_t *u, const uint8_t *ram, unsigned line,
                       unsigned x0, unsigned x1, uint8_t *out)
{
    const unsigned mode = u->mode & 7u;
    const unsigned size = k_mode_size[mode];
    const unsigned span = byte_pixels(mode);

    if (x1 > ELK_LINE_PIXELS)
    {
        x1 = ELK_LINE_PIXELS;
    }
    if (x0 >= x1)
    {
        return;
    }
    if (line >= k_mode_lines[mode] || u->ra >= 8u)
    {
        memset(out + x0, 0, x1 - x0);
    }
    else
    {
        const unsigned bpp = k_mode_bpp[mode];
        const unsigned wide = bpp * (80u / elk_mode_bytes(mode));
        uint8_t *p = out + x0;

        for (unsigned x = x0 / span; x < (x1 + span - 1u) / span; x++)
        {
            unsigned a = (unsigned)u->addr + x * 8u;
            unsigned d;

            if ((a & 0x8000u) != 0u)
            {
                a -= size;
            }
            d = ram[a & 0x7FFFu];
            for (unsigned i = 0; i < 8u / bpp; i++)
            {
                unsigned idx = (((d >> 7) & 1u) << 3) | (((d >> 5) & 1u) << 2) |
                               (((d >> 3) & 1u) << 1) | ((d >> 1) & 1u);
                uint8_t c;

                idx &= bpp == 1u ? 0x8u : (bpp == 2u ? 0xAu : 0xFu);
                c = u->pen[idx];
                for (unsigned k = 0; k < wide; k++)
                {
                    *p++ = c;
                }
                d <<= 1;
            }
        }
    }
}

void elk_ula_end_line(elk_ula_t *u)
{
    const unsigned mode = u->mode & 7u;

    if (u->ra < 8u)
    {
        u->addr++;
    }
    u->ra++;
    if (u->ra == k_mode_row_lines[mode])
    {
        u->ra = 0;
        u->addr = (uint16_t)(u->addr + ((mode & 4u) != 0u ? 0x138u : 0x278u));
    }
    if ((u->addr & 0x8000u) != 0u)
    {
        u->addr = (uint16_t)(u->addr - k_mode_size[mode]);
    }
}

void elk_ula_draw_line(elk_ula_t *u, const uint8_t *ram, unsigned line,
                       uint8_t *out)
{
    elk_ula_draw_span(u, ram, line, 0, ELK_LINE_PIXELS, out);
    elk_ula_end_line(u);
}
