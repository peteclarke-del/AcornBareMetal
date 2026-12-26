#include "acorn_text.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void puts_(acorn_text_t *t, const char *s)
{
    while (*s != '\0')
    {
        acorn_text_put(t, (uint8_t)*s++);
    }
}

int main(void)
{
    acorn_text_t t;
    char out[4096];

    acorn_text_reset(&t);
    puts_(&t, "Acorn Electron\r\n\nBASIC\r\n>");
    CHECK(acorn_text_contains(&t, "Acorn Electron"));
    CHECK(acorn_text_contains(&t, "BASIC\n>"));
    CHECK(t.y == 3 && t.x == 1);

    /* Mode change sets the size and clears. */
    acorn_text_put(&t, 22);
    acorn_text_put(&t, 0);
    CHECK(t.cols == 80 && t.rows == 32);
    CHECK(!acorn_text_contains(&t, "BASIC"));

    /* TAB(x,y) and wrap at the right edge. */
    acorn_text_put(&t, 31);
    acorn_text_put(&t, 78);
    acorn_text_put(&t, 2);
    puts_(&t, "abc");
    CHECK(t.y == 3 && t.x == 1);
    acorn_text_snapshot(&t, out, sizeof out);
    CHECK(strstr(out, "\n\n") != NULL);
    CHECK(strstr(out, "ab\nc") != NULL);

    /* Parameter bytes of other VDU codes are swallowed, not printed. */
    acorn_text_put(&t, 12);
    acorn_text_put(&t, 19);
    for (int i = 0; i < 5; i++)
    {
        acorn_text_put(&t, 'X');
    }
    puts_(&t, "ok");
    CHECK(!acorn_text_contains(&t, "X"));
    CHECK(acorn_text_contains(&t, "ok"));

    /* Scrolling off the bottom. */
    acorn_text_put(&t, 22);
    acorn_text_put(&t, 6);
    acorn_text_put(&t, 31);
    acorn_text_put(&t, 0);
    acorn_text_put(&t, 24);
    puts_(&t, "last\r\nnext");
    CHECK(t.rows == 25 && t.y == 24);
    acorn_text_snapshot(&t, out, sizeof out);
    CHECK(strstr(out, "last\nnext") != NULL);

    /* Delete steps back and blanks. */
    acorn_text_put(&t, 12);
    puts_(&t, "ab");
    acorn_text_put(&t, 127);
    CHECK(acorn_text_contains(&t, "a") && !acorn_text_contains(&t, "ab"));

    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("elk text tests passed\n");
    return 0;
}
