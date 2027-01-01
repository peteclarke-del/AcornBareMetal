#include "bbc_display.h"

#include <string.h>

/* Cost: stretch with strong scanlines added 1.5 ms on the Pi 3B+ and 0.4 ms
 * on the Pi 4 over the same loop with them off; 500k is the part that is the
 * scanlines. Light and strong run the same code. */
static const bbc_display_info_t k_display[BBC_DISPLAY_COUNT] = {
    {"generic", "Generic RGB", BBC_SCANLINES_OFF, 0u,
     "pure RGB, no processing"},
    {"rgb_light", "RGB monitor, light scanlines", BBC_SCANLINES_LIGHT, 500u,
     "dark rows at 3/4, measured on a Pi 3B+ and a Pi 4"},
    {"rgb_strong", "RGB monitor, strong scanlines", BBC_SCANLINES_STRONG, 500u,
     "dark rows at 3/8, measured on a Pi 3B+ and a Pi 4"},
};

const bbc_display_info_t *bbc_display_info(bbc_display_t type)
{
    return &k_display[(unsigned)type < BBC_DISPLAY_COUNT
                          ? (unsigned)type
                          : BBC_DISPLAY_RGB_STRONG];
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
