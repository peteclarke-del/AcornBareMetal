#include "bbc_display.h"

/* Cost in thousands of instructions a field, counted in QEMU and not timed on
 * a board: the extra of the stretched MODE 7 scrolling loop with the type on
 * over the same loop with it off (mode7-scan-light and mode7-scan-strong over
 * mode7-stretch in test/perf/baseline.json). That is the busiest of the perf
 * loops: 0.86M and 1.14M on average, 0.91M and 1.16M on the worst field,
 * rounded up. The dim runs once for each shade a source line shows, at most
 * two on a stretched picture. A million counted costs about 0.9 ms on a
 * Pi 3B+ and 0.5 ms on a Pi 4. */
static const bbc_display_info_t k_display[BBC_DISPLAY_COUNT] = {
    {"generic", "Generic RGB", BBC_SCANLINES_OFF, 0u, 0u,
     "pure RGB, no processing"},
    {"rgb_light", "RGB monitor, light scanlines", BBC_SCANLINES_LIGHT, 0u, 1000u,
     "dark rows at 3/4 graded by cover, counted in QEMU"},
    {"rgb_strong", "RGB monitor, strong scanlines", BBC_SCANLINES_STRONG, 0u, 1200u,
     "dark rows at 3/8 graded by cover, counted in QEMU"},
    /* The phosphor peaks are from the standard phosphor table (P1 willemite
     * 525 nm, P3 602 nm, P4 a white mix of two phosphors); the
     * RGB value is a screen colour near that peak, picked by eye, not taken from
     * a cited table. Nothing is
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
                          : BBC_DISPLAY_GENERIC];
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
        const char *a = name;
        const char *b = k_display[i].ini;

        for (; *a != '\0' && *b != '\0'; a++, b++)
        {
            char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + 32) : *a;

            if (ca != *b)
            {
                break;
            }
        }
        if (*a == '\0' && *b == '\0')
        {
            return i;
        }
    }
    return -1;
}
