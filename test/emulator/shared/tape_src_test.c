#include "tape_src.h"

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

/* Header lines are skipped; times must increase. */
static void test_capture(void)
{
    static const char text[] = "BBC-CASSETTE-CAPTURE 1\n"
                               "100 1\n300 0\n300 1\n900 1\n";
    uint64_t edge = 0;
    tape_src_t *s = tape_src_open((const uint8_t *)text, sizeof(text) - 1,
                                  NULL, 0);

    CHECK(s != NULL);
    CHECK(tape_src_length(s) == 900);
    CHECK(tape_src_position(s) == 0);
    CHECK(tape_src_peek(s, &edge) && edge == 100);
    CHECK(tape_src_peek(s, &edge) && edge == 100);
    tape_src_advance(s);
    CHECK(tape_src_position(s) == 100);
    CHECK(tape_src_peek(s, &edge) && edge == 300);
    tape_src_advance(s);
    CHECK(tape_src_peek(s, &edge) && edge == 900);
    tape_src_advance(s);
    CHECK(tape_src_peek(s, &edge) == 0);
    tape_src_advance(s);
    CHECK(tape_src_position(s) == 900);
    tape_src_rewind(s);
    CHECK(tape_src_position(s) == 0);
    CHECK(tape_src_peek(s, &edge) && edge == 100);
    tape_src_close(s);
}

static void test_empty(void)
{
    uint64_t edge;
    tape_src_t *s = tape_src_open((const uint8_t *)"x\n", 2, NULL, 0);

    CHECK(s != NULL);
    CHECK(tape_src_peek(s, &edge) == 0);
    CHECK(tape_src_length(s) == 0);
    tape_src_close(s);
    CHECK(tape_src_peek(NULL, &edge) == 0);
    tape_src_close(NULL);
}

int main(void)
{
    test_capture();
    test_empty();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    puts("tape_src_test: ok");
    return 0;
}
