/* Unit tests for the log column: ring, wrapping, view and fit. */
#include "bbc_logpane.h"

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

static void add(bbc_logpane_t *p, const char *s)
{
    bbc_logpane_put(p, s, strlen(s));
}

static void test_basic(void)
{
    bbc_logpane_t p;
    bbc_logpane_row_t rows[8];

    bbc_logpane_init(&p);
    CHECK(!bbc_logpane_take_changed(&p));
    CHECK(bbc_logpane_view(&p, 20, 8, rows) == 0u);
    add(&p, "one\r\ntwo\n");
    CHECK(bbc_logpane_take_changed(&p));
    CHECK(!bbc_logpane_take_changed(&p));
    CHECK(bbc_logpane_view(&p, 20, 8, rows) == 2u);
    CHECK(strcmp(rows[0], "one") == 0);
    CHECK(strcmp(rows[1], "two") == 0);
}

static void test_redraw_limit(void)
{
    bbc_logpane_t p;
    unsigned redraws = 0;

    bbc_logpane_init(&p);
    CHECK(!bbc_logpane_take_due(&p));
    /* The first line after a quiet spell draws at once. */
    add(&p, "one\n");
    CHECK(bbc_logpane_take_due(&p));
    CHECK(!bbc_logpane_take_due(&p));
    /* A line a field draws once per BBC_LOGPANE_MIN_FIELDS fields. */
    for (unsigned field = 0; field < 100u; field++) {
        add(&p, "chatter\n");
        redraws += (unsigned)bbc_logpane_take_due(&p);
    }
    CHECK(redraws == 100u / BBC_LOGPANE_MIN_FIELDS);
    /* A line held back is not lost. */
    add(&p, "last\n");
    unsigned waited = 0;
    while (!bbc_logpane_take_due(&p) && waited < 100u) {
        waited++;
    }
    CHECK(waited < BBC_LOGPANE_MIN_FIELDS);
    CHECK(!bbc_logpane_take_due(&p));
}

static void test_partial_and_changed(void)
{
    bbc_logpane_t p;
    bbc_logpane_row_t rows[4];

    bbc_logpane_init(&p);
    add(&p, "half");
    CHECK(!bbc_logpane_take_changed(&p));
    CHECK(bbc_logpane_view(&p, 20, 4, rows) == 0u);
    add(&p, " done\n");
    CHECK(bbc_logpane_take_changed(&p));
    CHECK(bbc_logpane_view(&p, 20, 4, rows) == 1u);
    CHECK(strcmp(rows[0], "half done") == 0);
    bbc_logpane_touch(&p);
    CHECK(bbc_logpane_take_changed(&p));
}

static void test_controls(void)
{
    bbc_logpane_t p;
    bbc_logpane_row_t rows[2];

    bbc_logpane_init(&p);
    add(&p, "a\tb\x01\x7f\x1b[0mc\xc3\xa9\r\n");
    CHECK(bbc_logpane_view(&p, 30, 2, rows) == 1u);
    CHECK(strcmp(rows[0], "ab[0mc") == 0);
}

static void test_empty_and_long(void)
{
    bbc_logpane_t p;
    bbc_logpane_row_t rows[BBC_LOGPANE_ROWS_MAX];
    char big[400];

    bbc_logpane_init(&p);
    add(&p, "\n");
    CHECK(bbc_logpane_view(&p, 10, 4, rows) == 1u);
    CHECK(rows[0][0] == '\0');
    memset(big, 'x', sizeof(big) - 1u);
    big[sizeof(big) - 1u] = '\0';
    add(&p, big);
    add(&p, "\n");
    /* Cut at the line limit: 120 characters, 12 rows of 10. */
    CHECK(bbc_logpane_view(&p, 10, 40, rows) == 13u);
    CHECK(strlen(rows[1]) == 10u && strlen(rows[12]) == 10u);
}

static void test_wrap(void)
{
    bbc_logpane_t p;
    bbc_logpane_row_t rows[8];
    unsigned n;

    bbc_logpane_init(&p);
    add(&p, "control: client 192.168.0.100 logged in\n");
    n = bbc_logpane_view(&p, 20, 8, rows);
    CHECK(n == 3u);
    CHECK(strcmp(rows[0], "control: client") == 0);
    CHECK(strcmp(rows[1], "192.168.0.100 logged") == 0);
    CHECK(strcmp(rows[2], "in") == 0);
    bbc_logpane_init(&p);
    add(&p, "abcdefghijklmnopqrstuvwxy\n");
    n = bbc_logpane_view(&p, 10, 8, rows);
    CHECK(n == 3u);
    CHECK(strcmp(rows[0], "abcdefghij") == 0);
    CHECK(strcmp(rows[2], "uvwxy") == 0);
}

static void test_ring(void)
{
    bbc_logpane_t p;
    bbc_logpane_row_t rows[BBC_LOGPANE_ROWS_MAX];
    char line[16];

    bbc_logpane_init(&p);
    for (unsigned i = 0; i < BBC_LOGPANE_LINES + 5u; i++)
    {
        snprintf(line, sizeof(line), "line %u\n", i);
        add(&p, line);
    }
    CHECK(bbc_logpane_view(&p, 20, BBC_LOGPANE_ROWS_MAX, rows) ==
          BBC_LOGPANE_LINES);
    CHECK(strcmp(rows[0], "line 5") == 0);
    CHECK(strcmp(rows[BBC_LOGPANE_LINES - 1u], "line 36") == 0);
}

static void test_fewer_rows(void)
{
    bbc_logpane_t p;
    bbc_logpane_row_t rows[3];

    bbc_logpane_init(&p);
    add(&p, "a\nb\nc\nd\ne\n");
    CHECK(bbc_logpane_view(&p, 5, 3, rows) == 3u);
    CHECK(strcmp(rows[0], "c") == 0);
    CHECK(strcmp(rows[1], "d") == 0);
    CHECK(strcmp(rows[2], "e") == 0);
    CHECK(bbc_logpane_view(&p, 0, 3, rows) == 0u);
    CHECK(bbc_logpane_view(&p, BBC_LOGPANE_COLS_MAX + 1u, 3, rows) == 0u);
    /* A wrapped line cut by the rows keeps its tail. */
    bbc_logpane_init(&p);
    add(&p, "aaaa bbbb cccc\n");
    CHECK(bbc_logpane_view(&p, 5, 2, rows) == 2u);
    CHECK(strcmp(rows[0], "bbbb") == 0);
    CHECK(strcmp(rows[1], "cccc") == 0);
}

static void test_fit(void)
{
    bbc_layout_t lay;
    bbc_fps_rect_t area;
    unsigned cols;
    unsigned rows;

    memset(&lay, 0, sizeof(lay));
    lay.surround.w = 1280u;
    lay.surround.h = 720u;
    lay.picture.x = 160u;
    lay.picture.w = 960u;
    lay.picture.h = 720u;
    CHECK(bbc_logpane_fit(&lay, 8u, 16u, &area, &cols, &rows) == 1);
    CHECK(cols == 19u && rows == 44u);
    CHECK(area.x == 0u && area.y == 0u && area.w == 160u && area.h == 720u);
    /* The bar takes the bottom. */
    lay.bar.y = 690u;
    lay.bar.h = 30u;
    CHECK(bbc_logpane_fit(&lay, 8u, 16u, &area, &cols, &rows) == 1);
    CHECK(area.h == 690u && rows == 42u);
    /* A counter in the margin takes the top. */
    lay.counter.x = 20u;
    lay.counter.w = 100u;
    lay.counter.h = 40u;
    CHECK(bbc_logpane_fit(&lay, 8u, 16u, &area, &cols, &rows) == 1);
    CHECK(area.y == 40u && rows == 40u);
    /* The counter over the picture takes nothing. */
    lay.counter_over_picture = 1u;
    CHECK(bbc_logpane_fit(&lay, 8u, 16u, &area, &cols, &rows) == 1);
    CHECK(area.y == 0u);
    /* No margin, or too narrow a one. */
    lay.picture.x = 0u;
    CHECK(bbc_logpane_fit(&lay, 8u, 16u, &area, &cols, &rows) == 0);
    CHECK(area.w == 0u && cols == 0u && rows == 0u);
    lay.picture.x = 60u;
    CHECK(bbc_logpane_fit(&lay, 8u, 16u, &area, &cols, &rows) == 0);
}

int main(void)
{
    test_basic();
    test_redraw_limit();
    test_partial_and_changed();
    test_controls();
    test_empty_and_long();
    test_wrap();
    test_ring();
    test_fewer_rows();
    test_fit();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("logpane: ok\n");
    return 0;
}
