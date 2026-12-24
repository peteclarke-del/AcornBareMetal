/* Unit tests for notice kinds, levels and the on-screen queue. */
#include "bbc_notice.h"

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

static void test_levels(void)
{
    bbc_notice_levels_t l;

    bbc_notice_defaults(&l);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_VIEWER) == BBC_NOTICE_SHOW);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_CONTROL) == BBC_NOTICE_SHOW);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_DISC) == BBC_NOTICE_SHOW);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_NETWORK) == BBC_NOTICE_SHOW);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_CARD) == BBC_NOTICE_LOG);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_MENU) == BBC_NOTICE_LOG);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_TIMING) == BBC_NOTICE_LOG);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_INPUT) == BBC_NOTICE_LOG);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_MACHINE) == BBC_NOTICE_LOG);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_ERROR) == BBC_NOTICE_SHOW);

    CHECK(bbc_notice_set(&l, BBC_NOTICE_VIEWER, BBC_NOTICE_QUIET) == 0);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_VIEWER) == BBC_NOTICE_QUIET);
    /* An error cannot be silenced, by the setter or by a bad value. */
    CHECK(bbc_notice_set(&l, BBC_NOTICE_ERROR, BBC_NOTICE_QUIET) == -1);
    CHECK(bbc_notice_set(&l, BBC_NOTICE_ERROR, BBC_NOTICE_LOG) == -1);
    CHECK(bbc_notice_set(&l, BBC_NOTICE_ERROR, BBC_NOTICE_SHOW) == 0);
    l.level[BBC_NOTICE_ERROR] = BBC_NOTICE_QUIET;
    CHECK(bbc_notice_level(&l, BBC_NOTICE_ERROR) == BBC_NOTICE_SHOW);
    CHECK(bbc_notice_set(&l, BBC_NOTICE_DISC, (bbc_notice_level_t)9) == -1);
}

static void test_names(void)
{
    for (int k = 0; k < BBC_NOTICE_KINDS; k++) {
        const char *n = bbc_notice_kind_name((bbc_notice_kind_t)k);

        CHECK(n[0] != '\0' && bbc_notice_kind_parse(n) == k);
    }
    for (int v = 0; v < BBC_NOTICE_LEVELS; v++) {
        const char *n = bbc_notice_level_name((bbc_notice_level_t)v);

        CHECK(n[0] != '\0' && bbc_notice_level_parse(n) == v);
    }
    CHECK(bbc_notice_kind_parse("nope") == -1);
    CHECK(bbc_notice_level_parse("loud") == -1);
}

static void test_queue(void)
{
    bbc_notice_queue_t q;
    bbc_notice_levels_t l;
    uint64_t t = 1000000;

    memset(&q, 0, sizeof(q));
    bbc_notice_defaults(&l);
    CHECK(bbc_notice_current(&q, t) == NULL);

    /* Log only and quiet notices never reach the screen. */
    CHECK(bbc_notice_post(&q, &l, BBC_NOTICE_MENU, "menu") == BBC_NOTICE_LOG);
    bbc_notice_set(&l, BBC_NOTICE_DISC, BBC_NOTICE_QUIET);
    CHECK(bbc_notice_post(&q, &l, BBC_NOTICE_DISC, "disc") ==
          BBC_NOTICE_QUIET);
    CHECK(bbc_notice_current(&q, t) == NULL);

    CHECK(bbc_notice_post(&q, &l, BBC_NOTICE_VIEWER, "one") ==
          BBC_NOTICE_SHOW);
    CHECK(bbc_notice_post(&q, &l, BBC_NOTICE_CONTROL, "two") ==
          BBC_NOTICE_SHOW);
    CHECK(strcmp(bbc_notice_current(&q, t), "one") == 0);
    t += BBC_NOTICE_SHOWN_US - 1;
    CHECK(strcmp(bbc_notice_current(&q, t), "one") == 0);
    t += 1;
    CHECK(strcmp(bbc_notice_current(&q, t), "two") == 0);
    t += BBC_NOTICE_SHOWN_US;
    CHECK(bbc_notice_current(&q, t) == NULL);

    /* Past the queue the oldest make way. */
    for (int i = 0; i < 6; i++) {
        char text[8];

        snprintf(text, sizeof(text), "n%d", i);
        bbc_notice_post(&q, &l, BBC_NOTICE_ERROR, text);
    }
    CHECK(strcmp(bbc_notice_current(&q, t), "n2") == 0);
    t += BBC_NOTICE_SHOWN_US;
    CHECK(strcmp(bbc_notice_current(&q, t), "n3") == 0);

    /* Long text is cut, not overrun. */
    memset(&q, 0, sizeof(q));
    {
        char big[200];

        memset(big, 'x', sizeof(big) - 1);
        big[sizeof(big) - 1] = '\0';
        bbc_notice_post(&q, &l, BBC_NOTICE_ERROR, big);
        CHECK(strlen(bbc_notice_current(&q, t)) == BBC_NOTICE_TEXT_MAX);
    }
}

int main(void)
{
    test_levels();
    test_names();
    test_queue();
    if (failures != 0) {
        printf("notice: %d failures\n", failures);
        return 1;
    }
    printf("notice: all tests passed\n");
    return 0;
}
