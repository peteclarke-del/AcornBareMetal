/* Unit tests for the log text queue. */
#include "bbc_logq.h"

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

static void test_order(void)
{
    static bbc_logq_t q;
    char out[64];

    bbc_logq_init(&q);
    CHECK(bbc_logq_take(&q, out, sizeof(out)) == 0u);
    CHECK(bbc_logq_put(&q, "one\n", 4u));
    CHECK(bbc_logq_put(&q, "two\n", 4u));
    CHECK(bbc_logq_put(&q, "", 0u));
    CHECK(bbc_logq_take(&q, out, 5u) == 5u);
    CHECK(memcmp(out, "one\nt", 5u) == 0);
    CHECK(bbc_logq_take(&q, out, sizeof(out)) == 3u);
    CHECK(memcmp(out, "wo\n", 3u) == 0);
}

static void test_wrap_and_full(void)
{
    static bbc_logq_t q;
    static char big[BBC_LOGQ_SIZE];
    static char out[BBC_LOGQ_SIZE];

    bbc_logq_init(&q);
    memset(big, 'a', sizeof(big));
    CHECK(bbc_logq_put(&q, big, BBC_LOGQ_SIZE - 10u));
    CHECK(bbc_logq_take(&q, out, BBC_LOGQ_SIZE - 20u) == BBC_LOGQ_SIZE - 20u);
    /* 10 bytes held; this one wraps the end of the buffer. */
    memset(big, 'b', 100u);
    CHECK(bbc_logq_put(&q, big, 100u));
    CHECK(bbc_logq_take(&q, out, sizeof(out)) == 110u);
    CHECK(out[9] == 'a' && out[10] == 'b' && out[109] == 'b');
    /* A text that does not fit is dropped whole. */
    CHECK(bbc_logq_put(&q, big, BBC_LOGQ_SIZE));
    CHECK(!bbc_logq_put(&q, "x", 1u));
    CHECK(q.dropped == 1u);
    CHECK(bbc_logq_take(&q, out, sizeof(out)) == BBC_LOGQ_SIZE);
}

int main(void)
{
    test_order();
    test_wrap_and_full();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("logq: ok\n");
    return 0;
}
