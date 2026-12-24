/* Unit tests for the picture layout planner. */
#include "bbc_scale.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

#define MAXW 4096u

static void test_4_3(void)
{
    bbc_scale_plan_t p;

    bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 1920, 1080, MAXW, &p);
    CHECK(p.scale_x == 2 && p.lines == 4);
    CHECK(p.out_w == 1280 && p.out_h == 1024);
    CHECK(p.x0 == 320 && p.y0 == 28);

    bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 1280, 720, MAXW, &p);
    CHECK(p.scale_x == 1 && p.lines == 2);
    CHECK(p.out_w == 640 && p.out_h == 512 && p.x0 == 320 && p.y0 == 104);

    /* A screen smaller than the frame is clipped, not scaled down. */
    bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 600, 400, MAXW, &p);
    CHECK(p.scale_x == 1 && p.out_w == 600 && p.out_h == 400);
    CHECK(p.x0 == 0 && p.y0 == 0);
}

static void test_whole(void)
{
    bbc_scale_plan_t p;

    /* Axes scale independently: 3 wide, 2 high in rows of 512 source. */
    bbc_scale_plan(BBC_PICTURE_WHOLE, 640, 256, 2, 1920, 1080, MAXW, &p);
    CHECK(p.scale_x == 3 && p.lines == 4);
    CHECK(p.out_w == 1920 && p.out_h == 1024 && p.x0 == 0 && p.y0 == 28);

    bbc_scale_plan(BBC_PICTURE_WHOLE, 320, 256, 2, 1280, 720, MAXW, &p);
    CHECK(p.scale_x == 4 && p.lines == 2);
    CHECK(p.out_w == 1280 && p.out_h == 512);

    bbc_scale_plan(BBC_PICTURE_WHOLE, 640, 512, 1, 400, 300, MAXW, &p);
    CHECK(p.scale_x == 1 && p.lines == 1 && p.out_w == 400 && p.out_h == 300);
}

static void test_stretch(void)
{
    bbc_scale_plan_t p;
    uint16_t map[1920];

    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 1920, 1080, MAXW, &p);
    CHECK(p.scale_x == 0 && p.lines == 0);
    CHECK(p.out_w == 1920 && p.out_h == 1080 && p.x0 == 0 && p.y0 == 0);

    bbc_scale_xmap(map, p.out_w, 640);
    CHECK(map[0] == 0 && map[1919] == 639 && map[3] == 1 && map[2] == 0);
    for (unsigned x = 1; x < p.out_w; x++) {
        CHECK(map[x] >= map[x - 1] && map[x] - map[x - 1] <= 1);
    }
    CHECK(bbc_scale_srcrow(&p, 0, 256) == 0);
    CHECK(bbc_scale_srcrow(&p, 1079, 256) == 255);

    /* The line buffer caps the width and the picture is centred. */
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 3840, 2160, MAXW, &p);
    CHECK(p.out_w == 3840 && p.x0 == 0 && p.out_h == 2160);
    bbc_scale_plan(BBC_PICTURE_STRETCH, 640, 256, 2, 3840, 2160, 3000, &p);
    CHECK(p.out_w == 3000 && p.x0 == 420);
}

static void test_empty(void)
{
    bbc_scale_plan_t p;

    bbc_scale_plan(BBC_PICTURE_STRETCH, 0, 256, 2, 1920, 1080, MAXW, &p);
    CHECK(p.out_w == 0 && p.out_h == 0);
    bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 0, 0, MAXW, &p);
    CHECK(p.out_w == 0 && p.out_h == 0);
}

int main(void)
{
    test_4_3();
    test_whole();
    test_stretch();
    test_empty();
    if (failures != 0) {
        printf("scale: %d failures\n", failures);
        return 1;
    }
    printf("scale: all tests passed\n");
    return 0;
}
