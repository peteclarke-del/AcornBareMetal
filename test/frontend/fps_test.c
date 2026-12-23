/* Unit tests for the frame rate counter. */
#include "bbc_fps.h"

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

#define FIELD_US 20000u

/* Run n fields, each FIELD_US after the last, from time *t. */
static int run(bbc_fps_t *fps, uint64_t *t, int n, int presented, int late)
{
    int changed = 0;

    for (int i = 0; i < n; i++) {
        *t += FIELD_US;
        changed |= bbc_fps_field(fps, *t, presented, late);
    }
    return changed;
}

static void test_rate(void)
{
    bbc_fps_t fps;
    uint64_t t = 5000;

    bbc_fps_reset(&fps);
    CHECK(fps.text[0] == '\0');
    /* The first field only starts the clock. */
    CHECK(bbc_fps_field(&fps, t, 1, 0) == 0);
    CHECK(run(&fps, &t, 49, 1, 0) == 0 && fps.text[0] == '\0');
    CHECK(run(&fps, &t, 1, 1, 0) == 1);
    CHECK(strcmp(fps.text, "50.0") == 0 && fps.red == 0);
    /* The same reading is not reported twice. */
    CHECK(run(&fps, &t, 50, 1, 0) == 0);
    CHECK(strcmp(fps.text, "50.0") == 0);

    /* Fields not presented do not count. */
    CHECK(run(&fps, &t, 5, 0, 1) == 0);
    CHECK(run(&fps, &t, 45, 1, 0) == 1);
    CHECK(strcmp(fps.text, "45.0") == 0 && fps.red == 1);

    /* The next clean second goes back to normal. */
    CHECK(run(&fps, &t, 50, 1, 0) == 1);
    CHECK(strcmp(fps.text, "50.0") == 0 && fps.red == 0);

    /* One late field anywhere in the second is enough. */
    CHECK(run(&fps, &t, 20, 1, 0) == 0);
    CHECK(run(&fps, &t, 1, 1, 1) == 0);
    CHECK(run(&fps, &t, 29, 1, 0) == 1);
    CHECK(strcmp(fps.text, "50.0") == 0 && fps.red == 1);

    /* The rate is the fields over the time they took. */
    bbc_fps_reset(&fps);
    t = 0;
    CHECK(bbc_fps_field(&fps, t, 1, 0) == 0);
    for (int i = 1; i <= 60; i++) {
        (void)bbc_fps_field(&fps, (uint64_t)i * 16667u, 1, 0);
    }
    CHECK(strcmp(fps.text, "60.0") == 0);

    /* A reset forgets the reading and starts a new second. */
    bbc_fps_reset(&fps);
    CHECK(fps.text[0] == '\0' && !fps.started);
    t = 900000000u;
    CHECK(bbc_fps_field(&fps, t, 1, 0) == 0);
    CHECK(run(&fps, &t, 25, 1, 0) == 0);
    CHECK(run(&fps, &t, 25, 1, 0) == 1 && strcmp(fps.text, "50.0") == 0);
}

int main(void)
{
    test_rate();
    if (failures != 0) {
        printf("fps: %d failures\n", failures);
        return 1;
    }
    printf("fps: all tests passed\n");
    return 0;
}
