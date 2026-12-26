/* The boot screen owl is a brightness map cropped to its ink that fits a
 * 720-line screen with its status line. */
#include "bbc_owl.h"

#include <stdio.h>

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
    int width = bbc_owl_width();
    int height = bbc_owl_height();
    const unsigned char *owl = bbc_owl_pixels();
    long ink = 0;
    long full = 0;

    /* It fits a 720-line screen above the status line, which takes 57. */
    CHECK(width > 100 && width <= 1280);
    CHECK(height > 100 && height + 57 <= 720);
    for (long i = 0; i < (long)width * height; i++) {
        ink += owl[i] != 0;
        full += owl[i] == 255;
    }
    /* Cropped to its ink: every edge has some. Mostly solid, not grey. */
    CHECK(ink > (long)width * height / 10 && ink < (long)width * height);
    CHECK(full > ink / 2);
    for (int edge = 0; edge < 4; edge++) {
        int any = 0;

        for (int i = 0; i < (edge < 2 ? width : height); i++) {
            int x = edge < 2 ? i : (edge == 2 ? 0 : width - 1);
            int y = edge < 2 ? (edge == 0 ? 0 : height - 1) : i;

            any |= owl[y * width + x] != 0;
        }
        CHECK(any);
    }
    if (failures != 0) {
        printf("owl: %d failures\n", failures);
        return 1;
    }
    printf("owl: all tests passed\n");
    return 0;
}
