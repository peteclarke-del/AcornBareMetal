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
          bbc_display_info(BBC_DISPLAY_RGB_STRONG));

    for (int i = 0; i < BBC_DISPLAY_COUNT; i++) {
        const bbc_display_info_t *d = bbc_display_info((bbc_display_t)i);

        CHECK(d->ini != NULL && d->menu != NULL && d->source != NULL);
        CHECK(bbc_display_parse(d->ini) == i);
        for (int k = i + 1; k < BBC_DISPLAY_COUNT; k++) {
            CHECK(strcmp(d->ini, bbc_display_info((bbc_display_t)k)->ini) != 0);
            CHECK(strcmp(d->menu, bbc_display_info((bbc_display_t)k)->menu) != 0);
        }
    }
    CHECK(bbc_display_parse("scanlines") == -1);
    CHECK(bbc_display_parse("") == -1);
    CHECK(bbc_display_parse("Generic") == -1);

    if (failures != 0) {
        return 1;
    }
    printf("display tests passed\n");
    return 0;
}
