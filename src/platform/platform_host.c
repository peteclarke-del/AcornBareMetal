#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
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

uint8_t *bbc_platform_read_file(const char *path, size_t *size_out)
{
    FILE *file;
    long end;
    uint8_t *buffer;
    size_t got;

    if (path == NULL || size_out == NULL) {
        return NULL;
    }
    file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    if (fseek(file, 0, SEEK_END) != 0 || (end = ftell(file)) < 0 ||
        fseek(file, 0, SEEK_SET) != 0) {
        (void)fclose(file);
        return NULL;
    }
    buffer = (uint8_t *)malloc((size_t)end + 1u);
    if (buffer == NULL) {
        (void)fclose(file);
        return NULL;
    }
    got = fread(buffer, 1, (size_t)end, file);
    (void)fclose(file);
    if (got != (size_t)end) {
        free(buffer);
        return NULL;
    }
    buffer[got] = 0;
    *size_out = got;
    return buffer;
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
