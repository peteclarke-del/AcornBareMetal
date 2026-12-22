#ifndef BBC_HARNESS_H
#define BBC_HARNESS_H

#include <stddef.h>
#include <stdint.h>

#define BBC_DETAIL_MAX 320
#define BBC_SUITE_MAX 24
#define BBC_ID_MAX 96
#define BBC_TARGET_MAX 24

typedef enum {
    BBC_TEST_PASS = 0,
    BBC_TEST_FAIL,
    BBC_TEST_NOT_RUN,
    BBC_TEST_ERROR
} bbc_test_status_t;

const char *bbc_status_name(bbc_test_status_t status);

typedef struct {
    char suite[BBC_SUITE_MAX];
    char id[BBC_ID_MAX];
    char target[BBC_TARGET_MAX];
    bbc_test_status_t status;
    char detail[BBC_DETAIL_MAX];
    int has_metrics;
    uint64_t bus_cycles;
    uint64_t elapsed_ns;
} bbc_test_result_t;

typedef struct bbc_test_context {
    bbc_test_result_t result;
} bbc_test_context_t;

typedef void (*bbc_test_fn)(bbc_test_context_t *ctx);

typedef struct {
    const char *suite;
    const char *id;
    const char *tags;
    bbc_test_fn fn;
} bbc_test_case_t;

typedef struct {
    const char *name;
    const bbc_test_case_t *cases;
    size_t case_count;
} bbc_test_suite_t;

void bbc_test_begin(bbc_test_context_t *ctx, const bbc_test_case_t *test,
                    const char *target);
void bbc_test_pass(bbc_test_context_t *ctx, const char *detail);
void bbc_test_fail(bbc_test_context_t *ctx, const char *detail);
void bbc_test_not_run(bbc_test_context_t *ctx, const char *detail);
void bbc_test_error(bbc_test_context_t *ctx, const char *detail);
void bbc_test_set_metrics(bbc_test_context_t *ctx, uint64_t bus_cycles,
                          uint64_t elapsed_ns);

/* Write one JSON object line. Returns the number of characters written. */
size_t bbc_result_format_jsonl(const bbc_test_result_t *result, char *out,
                               size_t cap);

const bbc_test_suite_t *bbc_test_suites(size_t *count);

#endif
