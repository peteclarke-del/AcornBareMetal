/* The boot screen owl is plain text of one width and mirrors left to right. */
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

static char mirror(char c)
{
    switch (c) {
    case '/': return '\\';
    case '\\': return '/';
    case '(': return ')';
    case ')': return '(';
    case '<': return '>';
    case '>': return '<';
    default: return c;
    }
}

int main(void)
{
    int ink = 0;

    for (int y = 0; y < BBC_OWL_HEIGHT; y++) {
        const char *line = bbc_owl_line(y);

        CHECK(strlen(line) == BBC_OWL_WIDTH);
        for (int x = 0; x < BBC_OWL_WIDTH; x++) {
            CHECK(line[x] >= ' ' && line[x] <= '~');
            CHECK(mirror(line[x]) == line[BBC_OWL_WIDTH - 1 - x]);
            ink += line[x] != ' ';
        }
    }
    CHECK(ink > 150);
    CHECK(bbc_owl_line(-1)[0] == '\0' && bbc_owl_line(BBC_OWL_HEIGHT)[0] == '\0');
    if (failures != 0) {
        printf("owl: %d failures\n", failures);
        return 1;
    }
    printf("owl: all tests passed\n");
    return 0;
}
