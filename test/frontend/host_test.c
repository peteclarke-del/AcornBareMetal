/* Unit tests for the host description. */
#include "bbc_host.h"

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

static void test_capacity(void)
{
    bbc_host_t h;

    bbc_host_make(&h, BBC_HOST_PI4, 0);
    CHECK(bbc_host_capacity_k(&h) == 54000u);
    CHECK(h.budget_k == 45900u);
    bbc_host_make(&h, BBC_HOST_PI5, 0);
    CHECK(bbc_host_capacity_k(&h) == 96000u);
    bbc_host_make(&h, BBC_HOST_PI3, 0);
    CHECK(bbc_host_capacity_k(&h) == 22400u);
    CHECK(h.budget_k == 19040u);
    bbc_host_make(&h, BBC_HOST_ZERO2W, 0);
    CHECK(bbc_host_capacity_k(&h) == 16000u);
    CHECK(h.budget_k == 13600u);
}

static void test_clock(void)
{
    bbc_host_t h;

    /* A throttled Pi 4 counts for less; a clock above the family's does not
     * count for more. */
    bbc_host_make(&h, BBC_HOST_PI4, 1500);
    CHECK(h.mhz == 1500u && bbc_host_capacity_k(&h) == 45000u);
    bbc_host_make(&h, BBC_HOST_PI4, 2000);
    CHECK(h.mhz == 1800u);
}

static void test_unknown(void)
{
    bbc_host_t u, z, bad;

    bbc_host_make(&u, BBC_HOST_UNKNOWN, 0);
    bbc_host_make(&z, BBC_HOST_ZERO2W, 0);
    bbc_host_make(&bad, (bbc_host_family_t)99, 0);
    CHECK(u.budget_k == z.budget_k && bad.budget_k == z.budget_k);
    CHECK(bad.family == BBC_HOST_UNKNOWN);
    CHECK(strcmp(bbc_host_name(BBC_HOST_UNKNOWN), "unknown board") == 0);
}

static void test_parse(void)
{
    bbc_host_family_t f = BBC_HOST_UNKNOWN;

    CHECK(bbc_host_parse("PI4", &f) == 0 && f == BBC_HOST_PI4);
    CHECK(bbc_host_parse("zero2w", &f) == 0 && f == BBC_HOST_ZERO2W);
    CHECK(bbc_host_parse("pi3", &f) == 0 && f == BBC_HOST_PI3);
    CHECK(bbc_host_parse("pi5", &f) == 0 && f == BBC_HOST_PI5);
    CHECK(bbc_host_parse("pi9", &f) == -1 && f == BBC_HOST_PI5);
    CHECK(bbc_host_parse("unknown", &f) == -1);
    CHECK(bbc_host_reference()->family == BBC_HOST_PI4);
}

int main(void)
{
    test_capacity();
    test_clock();
    test_unknown();
    test_parse();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("host: ok\n");
    return 0;
}
