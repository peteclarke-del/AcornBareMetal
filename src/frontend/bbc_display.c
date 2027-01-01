#include "bbc_display.h"

#include <string.h>

/* Cost: stretch with strong scanlines added 1.5 ms on the Pi 3B+ and 0.4 ms
 * on the Pi 4 over the same loop with them off; 500k is the part that is the
 * scanlines. Light and strong run the same code. */
static const bbc_display_info_t k_display[BBC_DISPLAY_COUNT] = {
    {"generic", "Generic RGB", BBC_SCANLINES_OFF, 0u, 0u,
     "pure RGB, no processing"},
    {"rgb_light", "RGB monitor, light scanlines", BBC_SCANLINES_LIGHT, 0u, 500u,
     "dark rows at 3/4, measured on a Pi 3B+ and a Pi 4"},
    {"rgb_strong", "RGB monitor, strong scanlines", BBC_SCANLINES_STRONG, 0u, 500u,
     "dark rows at 3/8, measured on a Pi 3B+ and a Pi 4"},
    /* The phosphor peaks are from the standard phosphor table (P1 willemite
     * 525 nm, P3 602 nm, P4 white of two phosphors at 565 and 540 nm); the
     * RGB value is the screen colour chosen for that peak. Nothing is
     * computed per pixel, so they cost nothing and every board has them. */
    {"mono_green", "Monochrome, green (P1)", BBC_SCANLINES_OFF, 0x33FF66u, 0u,
     "P1 phosphor, peak 525 nm"},
    {"mono_amber", "Monochrome, amber (P3)", BBC_SCANLINES_OFF, 0xFFB000u, 0u,
     "P3 phosphor, peak 602 nm"},
    {"mono_white", "Monochrome, white (P4)", BBC_SCANLINES_OFF, 0xFFFFFFu, 0u,
     "P4 phosphor, white"},
};

const bbc_display_info_t *bbc_display_info(bbc_display_t type)
{
    return &k_display[(unsigned)type < BBC_DISPLAY_COUNT
                          ? (unsigned)type
                          : BBC_DISPLAY_RGB_STRONG];
}

uint32_t bbc_display_rgb(bbc_display_t type, uint32_t rgb)
{
    uint32_t tint = bbc_display_info(type)->tint;
    uint32_t y;

    if (tint == 0u)
    {
        return rgb;
    }
    y = (299u * ((rgb >> 16) & 0xFFu) + 587u * ((rgb >> 8) & 0xFFu) +
         114u * (rgb & 0xFFu) + 500u) / 1000u;
    return ((((tint >> 16) & 0xFFu) * y / 255u) << 16) |
           ((((tint >> 8) & 0xFFu) * y / 255u) << 8) |
           ((tint & 0xFFu) * y / 255u);
}

int bbc_display_parse(const char *name)
{
    for (int i = 0; i < BBC_DISPLAY_COUNT; i++)
    {
        if (strcmp(name, k_display[i].ini) == 0)
        {
            return i;
        }
    }
    return -1;
}
