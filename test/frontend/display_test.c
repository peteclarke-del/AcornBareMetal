/* Unit tests for the display type table. */
#include "bbc_display.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

int main(void)
{
    /* The generic type is free and draws no scanlines. */
    CHECK(bbc_display_info(BBC_DISPLAY_GENERIC)->cost_k == 0u);
    CHECK(bbc_display_info(BBC_DISPLAY_GENERIC)->level == BBC_SCANLINES_OFF);
    CHECK(bbc_display_info(BBC_DISPLAY_RGB_LIGHT)->level ==
          BBC_SCANLINES_LIGHT);
    CHECK(bbc_display_info(BBC_DISPLAY_RGB_STRONG)->level ==
          BBC_SCANLINES_STRONG);
    CHECK(bbc_display_info((bbc_display_t)99) ==
          bbc_display_info(BBC_DISPLAY_GENERIC));

    for (int i = 0; i < BBC_DISPLAY_COUNT; i++) {
        const bbc_display_info_t *d = bbc_display_info((bbc_display_t)i);

        CHECK(d->ini != NULL && d->menu != NULL && d->source != NULL);
        CHECK(bbc_display_parse(d->ini) == i);
        for (int k = i + 1; k < BBC_DISPLAY_COUNT; k++) {
            CHECK(strcmp(d->ini, bbc_display_info((bbc_display_t)k)->ini) != 0);
            CHECK(strcmp(d->menu, bbc_display_info((bbc_display_t)k)->menu) != 0);
        }
    }
    /* Colour types leave colours alone; monochrome maps by luminance. */
    CHECK(bbc_display_rgb(BBC_DISPLAY_GENERIC, 0x123456u) == 0x123456u);
    CHECK(bbc_display_rgb(BBC_DISPLAY_RGB_STRONG, 0xFFFFFFu) == 0xFFFFFFu);
    CHECK(bbc_display_rgb(BBC_DISPLAY_MONO_GREEN, 0x000000u) == 0u);
    CHECK(bbc_display_rgb(BBC_DISPLAY_MONO_GREEN, 0xFFFFFFu) == 0x33FF66u);
    CHECK(bbc_display_rgb(BBC_DISPLAY_MONO_AMBER, 0xFFFFFFu) == 0xFFB000u);
    CHECK(bbc_display_rgb(BBC_DISPLAY_MONO_WHITE, 0xFFFFFFu) == 0xFFFFFFu);
    for (int t = BBC_DISPLAY_MONO_GREEN; t <= BBC_DISPLAY_MONO_WHITE; t++) {
        /* Green is brighter than red, which is brighter than blue. */
        uint32_t g = bbc_display_rgb((bbc_display_t)t, 0x00FF00u);
        uint32_t r = bbc_display_rgb((bbc_display_t)t, 0xFF0000u);
        uint32_t b = bbc_display_rgb((bbc_display_t)t, 0x0000FFu);
        uint32_t w = bbc_display_rgb((bbc_display_t)t, 0xFFFFFFu);

        CHECK(g > r && r > b && w >= g);
        CHECK(bbc_display_info((bbc_display_t)t)->cost_k == 0u);
        CHECK(bbc_display_info((bbc_display_t)t)->level == BBC_SCANLINES_OFF);
    }
    CHECK(bbc_display_parse("scanlines") == -1);
    CHECK(bbc_display_parse("") == -1);
    CHECK(bbc_display_parse("Generic") == BBC_DISPLAY_GENERIC);
    CHECK(bbc_display_parse("RGB_Strong") == BBC_DISPLAY_RGB_STRONG);
    CHECK(bbc_display_parse("generic ") == -1);

    if (failures != 0) {
        return 1;
    }
    printf("display tests passed\n");
    return 0;
}
