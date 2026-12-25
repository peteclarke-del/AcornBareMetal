#include "bbc_statusbar.h"

#include <stdio.h>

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

static bbc_scale_plan_t plan_for(bbc_picture_t mode, unsigned w, unsigned h)
{
    bbc_scale_plan_t p;

    bbc_scale_plan(mode, 640, 256, 2, w, h, 1920, &p);
    return p;
}

static void test_scale(void)
{
    CHECK(bbc_statusbar_scale(640) == 1u);
    CHECK(bbc_statusbar_scale(1280) == 1u);
    CHECK(bbc_statusbar_scale(1439) == 1u);
    CHECK(bbc_statusbar_scale(1440) == 2u);
    CHECK(bbc_statusbar_scale(1920) == 2u);
}

/* 720p leaves 104 rows above and below a 4:3 picture: no change. */
static void test_720p(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_4_3, 1280, 720);
    bbc_scale_plan_t before = p;
    bbc_statusbar_layout_t b;

    CHECK(bbc_statusbar_layout(1280, 720, &p, &b) == 1);
    CHECK(b.x == 0 && b.w == 1280 && b.h == 16 && b.y == 704);
    CHECK(b.overlap == 0);
    CHECK(p.y0 == before.y0 && p.out_h == before.out_h);
}

/* 1080p: the 1280x1024 picture sits 28 rows down; a double size bar needs
 * 32, so the picture moves up 4 and nothing is covered. */
static void test_1080p(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_4_3, 1920, 1080);
    bbc_statusbar_layout_t b;

    CHECK(p.out_h == 1024 && p.y0 == 28);
    CHECK(bbc_statusbar_layout(1920, 1080, &p, &b) == 1);
    CHECK(b.scale == 2 && b.h == 32 && b.y == 1048);
    CHECK(b.overlap == 0);
    CHECK(p.y0 == 24);
    CHECK(p.y0 + p.out_h <= b.y);
}

/* A picture that fills the screen cannot move: the bar covers its bottom. */
static void test_full(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_STRETCH, 1280, 720);
    bbc_statusbar_layout_t b;

    CHECK(p.y0 == 0 && p.out_h == 720);
    CHECK(bbc_statusbar_layout(1280, 720, &p, &b) == 1);
    CHECK(b.overlap == 16);
    CHECK(p.y0 == 0);

    p = plan_for(BBC_PICTURE_STRETCH, 1920, 1080);
    CHECK(bbc_statusbar_layout(1920, 1080, &p, &b) == 1);
    CHECK(b.overlap == 32 && b.y == 1048);
}

/* 576 lines: the 512 line picture has 32 rows to spare. */
static void test_576(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_4_3, 720, 576);
    bbc_statusbar_layout_t b;

    CHECK(bbc_statusbar_layout(720, 576, &p, &b) == 1);
    CHECK(b.y == 560 && b.overlap == 0);
    CHECK(p.y0 + p.out_h <= b.y);
}

/* Whatever the plan, the bar is on the screen and the overlap is exactly
 * the part of the picture below its top edge. */
static void test_sizes(void)
{
    static const unsigned sizes[][2] = {
        {640, 480}, {720, 576}, {800, 600}, {1024, 768}, {1280, 720},
        {1280, 1024}, {1366, 768}, {1600, 900}, {1920, 1080}, {1920, 1200},
        {2560, 1440}, {3840, 2160}};

    for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; i++)
    {
        for (int mode = 0; mode < BBC_PICTURE_COUNT; mode++)
        {
            unsigned w = sizes[i][0];
            unsigned h = sizes[i][1];
            bbc_scale_plan_t p = plan_for((bbc_picture_t)mode, w, h);
            bbc_scale_plan_t before = p;
            bbc_statusbar_layout_t b = {0, 0, 0, 0, 0, 0};
            unsigned bottom;

            CHECK(bbc_statusbar_layout(w, h, &p, &b) == 1);
            CHECK(b.y + b.h == h && b.x == 0 && b.w == w);
            CHECK(p.y0 <= before.y0 && p.x0 == before.x0);
            CHECK(p.out_h == before.out_h);
            bottom = p.y0 + p.out_h;
            CHECK(b.overlap == (bottom > b.y ? bottom - b.y : 0u));
            if (bottom + (before.y0 - p.y0) <= b.y)
            {
                CHECK(p.y0 == before.y0);
            }
        }
    }
}

static void test_empty(void)
{
    bbc_scale_plan_t p = plan_for(BBC_PICTURE_4_3, 1280, 720);
    bbc_statusbar_layout_t b;

    CHECK(bbc_statusbar_layout(0, 720, &p, &b) == 0);
    CHECK(bbc_statusbar_layout(1280, 8, &p, &b) == 0);
}

int main(void)
{
    test_scale();
    test_720p();
    test_1080p();
    test_full();
    test_576();
    test_sizes();
    test_empty();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("statusbar tests passed\n");
    return 0;
}
