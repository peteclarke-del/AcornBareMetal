#include "platform.h"

#include <stdio.h>
#include <time.h>

static uint64_t host_now_ns(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void host_run_platform_proof(bbc_test_context_t *ctx,
                                    const char *proof_id)
{
    char detail[BBC_DETAIL_MAX];

    (void)snprintf(detail, sizeof(detail),
                   "NOT RUN: %s needs a Pi Circle platform backend and real "
                   "hardware; this is the host build",
                   proof_id);
    bbc_test_not_run(ctx, detail);
}

static void host_describe(char *out, size_t cap)
{
#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__)
    const char *endian = "big";
#else
    const char *endian = "little";
#endif
    (void)snprintf(out, cap,
                   "compiler=%s pointer_bits=%u endian=%s clock=CLOCK_MONOTONIC",
                   __VERSION__, (unsigned)(sizeof(void *) * 8u), endian);
}

static void host_write(const char *text, size_t len)
{
    if (text != NULL && len > 0) {
        (void)fwrite(text, 1, len, stdout);
    }
    (void)fflush(stdout);
}

static int host_write_file(const char *path, const char *text, size_t len,
                           int append)
{
    FILE *file;

    if (path == NULL || text == NULL) {
        return -1;
    }
    file = fopen(path, append ? "a" : "w");
    if (file == NULL) {
        return -1;
    }
    (void)fwrite(text, 1, len, file);
    (void)fclose(file);
    return 0;
}

static const bbc_platform_t s_host_platform = {
    .name = "host",
    .kind = "host",
    .now_ns = host_now_ns,
    .run_platform_proof = host_run_platform_proof,
    .describe = host_describe,
    .write = host_write,
    .write_file = host_write_file,
};

const bbc_platform_t *bbc_platform_current(void)
{
    return &s_host_platform;
}
