/* Unit tests for notice kinds, levels and the log rule. */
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

static void test_quiet(void)
{
    bbc_notice_levels_t l;

    bbc_notice_defaults(&l);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_MENU) == BBC_NOTICE_LOG);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_DISC) == BBC_NOTICE_SHOW);
    bbc_notice_set(&l, BBC_NOTICE_DISC, BBC_NOTICE_QUIET);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_DISC) == BBC_NOTICE_QUIET);
    /* An error is logged whatever is asked of it. */
    CHECK(bbc_notice_set(&l, BBC_NOTICE_ERROR, BBC_NOTICE_QUIET) == -1);
    CHECK(bbc_notice_level(&l, BBC_NOTICE_ERROR) == BBC_NOTICE_SHOW);
}

int main(void)
{
    test_levels();
    test_names();
    test_quiet();
    if (failures != 0) {
        printf("notice: %d failures\n", failures);
        return 1;
    }
    printf("notice: all tests passed\n");
    return 0;
}
