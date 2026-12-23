#include "platform.h"

#include "circle_hal.h"
#include "format.h"

static uint64_t pi_now_ns(void)
{
    return bbc_circle_now_ns();
}

static void pi_describe(char *out, size_t cap)
{
    bbc_circle_describe(out, cap);
}

static void pi_write(const char *text, size_t len)
{
    bbc_circle_write(text, len);
}

static int pi_write_file(const char *path, const char *text, size_t len,
                         int append)
{
    return bbc_circle_write_file(path, text, len, append);
}

uint8_t *bbc_platform_read_file(const char *path, size_t *size_out)
{
    return bbc_circle_read_file(path, size_out);
}

static void pi_run_platform_proof(bbc_test_context_t *ctx,
                                  const char *proof_id)
{
    char detail[BBC_DETAIL_MAX];
    int result;

    detail[0] = '\0';
    result = bbc_circle_check_proof(proof_id, detail, sizeof(detail));
    if (detail[0] == '\0') {
        (void)bbc_snprintf(detail, sizeof(detail),
                           "NOT RUN: %s has no Circle proof hook", proof_id);
    }

    if (result > 0) {
        bbc_test_pass(ctx, detail);
    } else if (result == 0) {
        bbc_test_fail(ctx, detail);
    } else {
        bbc_test_not_run(ctx, detail);
    }
}

#if RASPPI == 4
#define PI_BOARD "raspi4b"
#define PI_NAME "pi4"
#elif RASPPI >= 5
#define PI_BOARD "raspi5"
#define PI_NAME "pi5"
#else
#define PI_BOARD "raspi3b"
#define PI_NAME "pi3b"
#endif

static const bbc_platform_t s_pi_platform = {
#ifdef BBC_QEMU
    .name = "qemu-" PI_BOARD,
    .kind = "qemu",
#else
    .name = PI_NAME,
    .kind = "pi",
#endif
    .now_ns = pi_now_ns,
    .run_platform_proof = pi_run_platform_proof,
    .describe = pi_describe,
    .write = pi_write,
    .write_file = pi_write_file,
};

const bbc_platform_t *bbc_platform_current(void)
{
    return &s_pi_platform;
}
