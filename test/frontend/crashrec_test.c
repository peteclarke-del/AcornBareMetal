/* Unit tests for the crash record format. */
#include "crashrec.h"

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

static void test_round_trip(void)
{
    char text[CRASHREC_MAX];
    char v[64];
    crashrec_t r = {"panic: bad thing", "b7", 91, 4550, "one\ntwo\nthree\n"};
    size_t n = crashrec_format(text, sizeof text, &r);

    CHECK(n == strlen(text));
    CHECK(crashrec_get(text, "cause", v, sizeof v) == 0 && strcmp(v, "panic: bad thing") == 0);
    CHECK(crashrec_get(text, "build", v, sizeof v) == 0 && strcmp(v, "b7") == 0);
    CHECK(crashrec_get(text, "uptime_s", v, sizeof v) == 0 && strcmp(v, "91") == 0);
    CHECK(crashrec_get(text, "fields", v, sizeof v) == 0 && strcmp(v, "4550") == 0);
    CHECK(strstr(text, "log:\none\ntwo\nthree\n") != NULL);
    CHECK(crashrec_get(text, "nothing", v, sizeof v) == 0 && v[0] == '\0');
    CHECK(crashrec_get("not a record\n", "cause", v, sizeof v) == -1);
}

static void test_tail_is_cut_to_fit(void)
{
    char text[90];
    crashrec_t r = {"c", "b", 1, 2, "aaaaaaaaaa\nbbbbbbbbbb\ncccccccccc\ndddddddddd\n"};
    size_t n = crashrec_format(text, sizeof text, &r);

    CHECK(n < sizeof text && n == strlen(text));
    CHECK(strstr(text, "dddddddddd\n") != NULL);
    CHECK(strstr(text, "aaaaaaaaaa") == NULL);
    /* The kept tail starts at a line. */
    CHECK(strstr(text, "log:\n") != NULL);
    CHECK(strncmp(strstr(text, "log:\n") + 5, "aaa", 3) != 0);
    {
        char tiny[10];

        CHECK(crashrec_format(tiny, sizeof tiny, &r) == sizeof tiny - 1);
    }
}

static void test_cause(void)
{
    char c[16];

    crashrec_cause("first\nsecond line is long\n\n", 27, c, sizeof c);
    CHECK(strcmp(c, "second line is l") != 0 && strlen(c) == 15);
    crashrec_cause("only", 4, c, sizeof c);
    CHECK(strcmp(c, "only") == 0);
    crashrec_cause("", 0, c, sizeof c);
    CHECK(c[0] == '\0');
}

int main(void)
{
    test_round_trip();
    test_tail_is_cut_to_fit();
    test_cause();
    if (failures == 0) {
        printf("crashrec: all tests passed\n");
    }
    return failures != 0;
}
