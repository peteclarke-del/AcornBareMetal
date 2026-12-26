/* The boot screen owl is shade cells, every line the same width, and fits a
 * 720-line screen with its status line at four pixels a cell or more. */
#include "bbc_owl.h"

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
    int width = bbc_owl_width();
    int height = bbc_owl_height();
    int ink = 0;

    CHECK(width > 0 && width * 4 <= 1280);
    /* A cell is twice as tall as wide; the status line takes 57 lines. */
    CHECK(height > 0 && height * 8 + 57 <= 720);
    for (int y = 0; y < height; y++) {
        const char *line = bbc_owl_line(y);

        CHECK((int)strlen(line) == width);
        for (int x = 0; line[x] != '\0'; x++) {
            CHECK(line[x] == ' ' ||
                  (line[x] >= '1' && line[x] <= '0' + BBC_OWL_SHADES));
            ink += line[x] != ' ';
        }
    }
    CHECK(ink > 150);
    CHECK(bbc_owl_line(0)[0] != '\0');
    CHECK(bbc_owl_line(-1)[0] == '\0' && bbc_owl_line(height)[0] == '\0');
    if (failures != 0) {
        printf("owl: %d failures\n", failures);
        return 1;
    }
    printf("owl: all tests passed\n");
    return 0;
}
