/* Unit tests for the screen layout: overlays stay out of the picture. */
#include "bbc_layout.h"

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

#define MAXW 4096u

typedef struct
{
    const char *name;
    unsigned w, h;
} screen_t;

static const screen_t screens[] = {
    {"720p", 1280, 720},
    {"1080p", 1920, 1080},
    {"1024x768", 1024, 768},
    {"15kHz 720x576", 720, 576},
    {"remote", 640, 512},
};

static int inside(const bbc_fps_rect_t *r, const bbc_fps_rect_t *s)
{
    return r->x + r->w <= s->x + s->w && r->y + r->h <= s->y + s->h;
}

/* One screen, picture mode, frame height and bar setting. */
static void one(const screen_t *sc, bbc_picture_t mode, unsigned src_h,
                unsigned repeat, int with_bar)
{
    bbc_scale_plan_t plan;
    bbc_statusbar_layout_t bl;
    bbc_layout_t l;
    int bar = 0;

    bbc_scale_plan(mode, 640, src_h, repeat, sc->w, sc->h, MAXW, &plan);
    if (with_bar)
    {
        bar = bbc_statusbar_layout(sc->w, sc->h, &plan, &bl);
    }
    bbc_layout_make(sc->w, sc->h, &plan, bar ? &bl : NULL, 60u, 28u, 24u,
                    &l);
    CHECK(inside(&l.picture, &l.surround));
    CHECK(inside(&l.counter, &l.surround));
    CHECK(inside(&l.notice, &l.surround));
    if (!l.counter_over_picture)
    {
        CHECK(!bbc_layout_meets(&l.counter, &l.picture));
    }
    if (!l.notice_over_picture)
    {
        CHECK(!bbc_layout_meets(&l.notice, &l.picture));
    }
    CHECK(!bbc_layout_meets(&l.counter, &l.bar));
    CHECK(!bbc_layout_meets(&l.notice, &l.bar));
    CHECK(!bbc_layout_meets(&l.notice, &l.counter));
    CHECK(l.counter.h == 28u && l.notice.h == 24u);
    /* The picture is never moved or shrunk by the overlays. */
    CHECK(l.picture.w == plan.out_w && l.picture.h == plan.out_h);
}

static void test_every_mode(void)
{
    for (unsigned s = 0; s < sizeof(screens) / sizeof(screens[0]); s++)
    {
        for (unsigned m = 0; m < BBC_PICTURE_COUNT; m++)
        {
            for (unsigned h = 256; h <= 512; h += 256)
            {
                for (int bar = 0; bar < 2; bar++)
                {
                    one(&screens[s], (bbc_picture_t)m, h, h == 256 ? 2 : 1,
                        bar);
                }
            }
        }
    }
}

/* The slot sizes the presenter derives from the font (8 x 16 cells, a
 * 12 character reading) and the scale it draws at: the picture is never
 * touched and no overlay falls onto it where a margin could hold it. */
static void test_presenter_sizes(void)
{
    for (unsigned s = 0; s < sizeof(screens) / sizeof(screens[0]); s++)
    {
        const screen_t *sc = &screens[s];

        for (unsigned m = 0; m < BBC_PICTURE_COUNT; m++)
        {
            for (int bar = 0; bar < 2; bar++)
            {
                bbc_scale_plan_t plan;
                bbc_statusbar_layout_t bl;
                bbc_layout_t l;
                unsigned scale, cw, ch, nh;

                bbc_scale_plan(m, 640, 256, 2, sc->w, sc->h, MAXW, &plan);
                if (bar && !bbc_statusbar_layout(sc->w, sc->h, &plan, &bl))
                {
                    continue;
                }
                scale = plan.scale_x != 0u
                            ? plan.scale_x
                            : (plan.out_w / 640u > 1u ? plan.out_w / 640u
                                                      : 1u);
                bbc_layout_counter_slot(12u, 8u, 16u, scale, &cw, &ch);
                nh = bbc_layout_notice_slot(16u, scale);
                bbc_layout_make(sc->w, sc->h, &plan, bar ? &bl : NULL, cw,
                                ch, nh, &l);
                CHECK(l.counter.w == cw && l.counter.h == ch);
                CHECK(l.notice.h == nh);
                CHECK(inside(&l.counter, &l.surround));
                CHECK(inside(&l.notice, &l.surround));
                CHECK(!bbc_layout_meets(&l.counter, &l.bar));
                CHECK(!bbc_layout_meets(&l.notice, &l.bar));
                if (!l.counter_over_picture)
                {
                    CHECK(!bbc_layout_meets(&l.counter, &l.picture));
                }
                if (!l.notice_over_picture)
                {
                    CHECK(!bbc_layout_meets(&l.notice, &l.picture));
                }
                /* A 4:3 picture leaves side margins on any wide screen,
                 * which hold the counter. Its rows above and below hold
                 * the notice at 720p; at 1080p the 2x text needs more than
                 * the 28 rows each side, so the notice falls back onto the
                 * picture. */
                if (m == BBC_PICTURE_4_3 && sc->w >= 1280u)
                {
                    CHECK(!l.counter_over_picture);
                    CHECK(l.notice_over_picture == (sc->h == 1080u));
                }
                if (m == BBC_PICTURE_4_3 && sc->h == 720u)
                {
                    CHECK(!l.notice_over_picture);
                }
            }
        }
    }
}

static void test_margins(void)
{
    bbc_scale_plan_t plan;
    bbc_statusbar_layout_t bl;
    bbc_layout_t l;

    /* 720p, 4:3: 640 x 512 centred, black all round. */
    bbc_scale_plan(BBC_PICTURE_4_3, 640, 256, 2, 1280, 720, MAXW, &plan);
    CHECK(bbc_statusbar_layout(1280, 720, &plan, &bl));
    bbc_layout_make(1280, 720, &plan, &bl, 60u, 28u, 24u, &l);
    CHECK(!l.counter_over_picture && !l.notice_over_picture);
    /* The counter is beside the picture, top right of the screen. */
    CHECK(l.counter.x == 1280u - 60u && l.counter.y == 0u);
    /* The notice is the lowest row above the bar. */
    CHECK(l.notice.y + l.notice.h == bl.y);
    CHECK(l.notice.x == l.picture.x && l.notice.w == l.picture.w);
}

static void test_top_margin_only(void)
{
    bbc_scale_plan_t plan = {0};
    bbc_layout_t l;

    /* Picture spans the width with 40 rows above and none below. */
    plan.out_w = 1280u;
    plan.out_h = 680u;
    plan.y0 = 40u;
    bbc_layout_make(1280, 720, &plan, NULL, 60u, 28u, 24u, &l);
    CHECK(!l.counter_over_picture);
    CHECK(l.counter.x + l.counter.w == 1280u && l.counter.y == 0u);
    /* The counter holds the top margin, so the notice goes on the picture. */
    CHECK(l.notice_over_picture);
    CHECK(l.notice.y + l.notice.h == 720u);
}

static void test_remote_fallback(void)
{
    bbc_scale_plan_t plan = {0};
    bbc_statusbar_layout_t bl;
    bbc_layout_t l;

    plan.out_w = 640u;
    plan.out_h = 512u;
    CHECK(bbc_statusbar_layout(640, 512, &plan, &bl));
    bbc_layout_make(640, 512, &plan, &bl, 60u, 24u, 24u, &l);
    /* No margin: the counter is the picture's top right corner and the
     * notice the rows just above the bar. */
    CHECK(l.counter_over_picture && l.notice_over_picture);
    CHECK(l.counter.x == 580u && l.counter.y == 0u);
    CHECK(l.notice.y + l.notice.h == bl.y);
    CHECK(bl.y == 496u);
    bbc_layout_make(640, 512, &plan, NULL, 60u, 24u, 24u, &l);
    CHECK(l.notice.y + l.notice.h == 512u);
}

static void test_none(void)
{
    bbc_scale_plan_t plan = {0};
    bbc_layout_t l;

    plan.out_w = 640u;
    plan.out_h = 512u;
    bbc_layout_make(640, 512, &plan, NULL, 0u, 0u, 0u, &l);
    CHECK(l.counter.h == 0u && l.notice.h == 0u);
    CHECK(l.surround.w == 640u && l.surround.h == 512u);
}

int main(void)
{
    test_every_mode();
    test_presenter_sizes();
    test_margins();
    test_top_margin_only();
    test_remote_fallback();
    test_none();
    if (failures == 0)
    {
        printf("layout: all passed\n");
    }
    return failures != 0;
}
