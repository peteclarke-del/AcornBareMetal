#include "bbc_harness.h"

#include "format.h"

#include <string.h>

static void copy_text(char *dst, size_t cap, const char *src)
{
    if (cap == 0) {
        return;
    }
    if (src == NULL) {
        src = "";
    }
    (void)bbc_snprintf(dst, cap, "%s", src);
}

const char *bbc_status_name(bbc_test_status_t status)
{
    switch (status) {
    case BBC_TEST_PASS:
        return "PASS";
    case BBC_TEST_FAIL:
        return "FAIL";
    case BBC_TEST_NOT_RUN:
        return "NOT RUN";
    case BBC_TEST_ERROR:
        return "ERROR";
    default:
        return "ERROR";
    }
}

void bbc_test_begin(bbc_test_context_t *ctx, const bbc_test_case_t *test,
                    const char *target)
{
    if (ctx == NULL || test == NULL) {
        return;
    }
    memset(ctx, 0, sizeof(*ctx));
    copy_text(ctx->result.suite, sizeof(ctx->result.suite), test->suite);
    copy_text(ctx->result.id, sizeof(ctx->result.id), test->id);
    copy_text(ctx->result.target, sizeof(ctx->result.target), target);
    ctx->result.status = BBC_TEST_ERROR;
    copy_text(ctx->result.detail, sizeof(ctx->result.detail),
              "test did not set a result");
}

static void set_result(bbc_test_context_t *ctx, bbc_test_status_t status,
                       const char *detail)
{
    if (ctx == NULL) {
        return;
    }
    ctx->result.status = status;
    copy_text(ctx->result.detail, sizeof(ctx->result.detail), detail);
}

void bbc_test_pass(bbc_test_context_t *ctx, const char *detail)
{
    set_result(ctx, BBC_TEST_PASS, detail);
}

void bbc_test_fail(bbc_test_context_t *ctx, const char *detail)
{
    set_result(ctx, BBC_TEST_FAIL, detail);
}

void bbc_test_not_run(bbc_test_context_t *ctx, const char *detail)
{
    set_result(ctx, BBC_TEST_NOT_RUN, detail);
}

void bbc_test_error(bbc_test_context_t *ctx, const char *detail)
{
    set_result(ctx, BBC_TEST_ERROR, detail);
}

void bbc_test_set_metrics(bbc_test_context_t *ctx, uint64_t bus_cycles,
                          uint64_t elapsed_ns)
{
    if (ctx == NULL) {
        return;
    }
    ctx->result.has_metrics = 1;
    ctx->result.bus_cycles = bus_cycles;
    ctx->result.elapsed_ns = elapsed_ns;
}

static size_t append_char(char *out, size_t cap, size_t pos, char ch)
{
    if (cap == 0) {
        return 0;
    }
    if (pos < cap - 1u) {
        out[pos] = ch;
        out[pos + 1u] = '\0';
        return pos + 1u;
    }
    out[cap - 1u] = '\0';
    return cap - 1u;
}

static size_t append_literal(char *out, size_t cap, size_t pos,
                             const char *text)
{
    while (*text != '\0') {
        pos = append_char(out, cap, pos, *text++);
    }
    return pos;
}

static size_t append_json_string(char *out, size_t cap, size_t pos,
                                 const char *text)
{
    pos = append_char(out, cap, pos, '"');
    if (text == NULL) {
        text = "";
    }
    while (*text != '\0') {
        unsigned char ch = (unsigned char)*text++;
        switch (ch) {
        case '"':
            pos = append_literal(out, cap, pos, "\\\"");
            break;
        case '\\':
            pos = append_literal(out, cap, pos, "\\\\");
            break;
        case '\b':
            pos = append_literal(out, cap, pos, "\\b");
            break;
        case '\f':
            pos = append_literal(out, cap, pos, "\\f");
            break;
        case '\n':
            pos = append_literal(out, cap, pos, "\\n");
            break;
        case '\r':
            pos = append_literal(out, cap, pos, "\\r");
            break;
        case '\t':
            pos = append_literal(out, cap, pos, "\\t");
            break;
        default:
            if (ch < 0x20u) {
                char buf[8];
                (void)bbc_snprintf(buf, sizeof(buf), "\\u%04x",
                                   (unsigned)ch);
                pos = append_literal(out, cap, pos, buf);
            } else {
                pos = append_char(out, cap, pos, (char)ch);
            }
            break;
        }
    }
    return append_char(out, cap, pos, '"');
}

static size_t append_u64(char *out, size_t cap, size_t pos, uint64_t value)
{
    char buf[32];
    (void)bbc_snprintf(buf, sizeof(buf), "%llu",
                       (unsigned long long)value);
    return append_literal(out, cap, pos, buf);
}

size_t bbc_result_format_jsonl(const bbc_test_result_t *result, char *out,
                               size_t cap)
{
    size_t pos = 0;

    if (out == NULL || cap == 0) {
        return 0;
    }
    if (result == NULL) {
        out[0] = '\0';
        return 0;
    }

    pos = append_literal(out, cap, pos, "{\"suite\":");
    pos = append_json_string(out, cap, pos, result->suite);
    pos = append_literal(out, cap, pos, ",\"id\":");
    pos = append_json_string(out, cap, pos, result->id);
    pos = append_literal(out, cap, pos, ",\"target\":");
    pos = append_json_string(out, cap, pos, result->target);
    pos = append_literal(out, cap, pos, ",\"status\":");
    pos = append_json_string(out, cap, pos, bbc_status_name(result->status));
    pos = append_literal(out, cap, pos, ",\"detail\":");
    pos = append_json_string(out, cap, pos, result->detail);

    if (result->has_metrics) {
        pos = append_literal(out, cap, pos, ",\"metrics\":{\"bus_cycles\":");
        pos = append_u64(out, cap, pos, result->bus_cycles);
        pos = append_literal(out, cap, pos, ",\"elapsed_ns\":");
        pos = append_u64(out, cap, pos, result->elapsed_ns);
        pos = append_char(out, cap, pos, '}');
    }

    pos = append_char(out, cap, pos, '}');

    return pos;
}
