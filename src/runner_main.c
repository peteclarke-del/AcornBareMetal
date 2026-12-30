#include "bbc_harness.h"
#include "format.h"
#include "platform.h"
#include "scenario.h"
#include "scenario_exec.h"
#include "sha256.h"

#include <stdlib.h>
#include <string.h>

static void runner_write(const bbc_platform_t *platform, const char *text,
                         size_t len)
{
    if (platform->write != NULL && text != NULL && len > 0) {
        platform->write(text, len);
    }
}

static void runner_puts(const bbc_platform_t *platform, const char *text)
{
    if (text == NULL) {
        return;
    }
    runner_write(platform, text, strlen(text));
}

static const bbc_test_suite_t *find_suite(const char *name)
{
    size_t count = 0;
    const bbc_test_suite_t *suites = bbc_test_suites(&count);

    for (size_t i = 0; i < count; i++) {
        if (strcmp(suites[i].name, name) == 0) {
            return &suites[i];
        }
    }
    return NULL;
}

static void usage(const bbc_platform_t *platform, const char *exe)
{
    char line[384];

    (void)bbc_snprintf(line, sizeof(line),
                       "Usage: %s [--suite NAME] [--report FILE] [--list]\n",
                       exe);
    runner_puts(platform, line);
    (void)bbc_snprintf(line, sizeof(line),
                       "       %s --suite scenarios --scenario FILE ... "
                       "[--assets FILE] [--report FILE]\n",
                       exe);
    runner_puts(platform, line);
}

static void list_suites(const bbc_platform_t *platform)
{
    size_t count = 0;
    const bbc_test_suite_t *suites = bbc_test_suites(&count);
    char line[256];

    for (size_t s = 0; s < count; s++) {
        (void)bbc_snprintf(line, sizeof(line), "suite %s (%zu tests)\n",
                           suites[s].name, suites[s].case_count);
        runner_puts(platform, line);
        for (size_t i = 0; i < suites[s].case_count; i++) {
            (void)bbc_snprintf(line, sizeof(line), "  %s  %s\n",
                               suites[s].cases[i].id,
                               suites[s].cases[i].tags);
            runner_puts(platform, line);
        }
    }
}

static int open_report_file(const bbc_platform_t *platform, const char *path)
{
    char line[256];

    if (path == NULL) {
        return 0;
    }
    if (platform->write_file == NULL ||
        platform->write_file(path, "", 0, 0) != 0) {
        (void)bbc_snprintf(line, sizeof(line), "cannot write report: %s\n",
                           path);
        runner_puts(platform, line);
        return -1;
    }
    return 0;
}

typedef struct {
    size_t pass;
    size_t fail;
    size_t not_run;
    size_t error;
} runner_counts_t;

static void emit_result(const bbc_platform_t *platform,
                        const char *report_path, bbc_test_context_t *ctx,
                        runner_counts_t *counts)
{
    char line[2048];
    size_t len = bbc_result_format_jsonl(&ctx->result, line, sizeof(line));

    runner_write(platform, line, len);
    runner_puts(platform, "\n");
    if (report_path != NULL) {
        (void)platform->write_file(report_path, line, len, 1);
        (void)platform->write_file(report_path, "\n", 1, 1);
    }

    switch (ctx->result.status) {
    case BBC_TEST_PASS:
        counts->pass++;
        break;
    case BBC_TEST_FAIL:
        counts->fail++;
        break;
    case BBC_TEST_NOT_RUN:
        counts->not_run++;
        break;
    case BBC_TEST_ERROR:
    default:
        counts->error++;
        break;
    }
}

static void emit_summary(const bbc_platform_t *platform, const char *suite_name,
                         size_t total, const runner_counts_t *counts)
{
    char line[384];
    const char *status = counts->fail > 0 || counts->error > 0
                             ? "FAIL"
                             : (counts->not_run > 0 ? "INCOMPLETE" : "PASS");

    (void)bbc_snprintf(line, sizeof(line),
                       "summary suite=%s target=%s total=%zu pass=%zu "
                       "fail=%zu not_run=%zu error=%zu status=%s\n",
                       suite_name, platform->name, total, counts->pass,
                       counts->fail, counts->not_run, counts->error, status);
    runner_puts(platform, line);
}

#define MAX_SCENARIO_FILES 512
#define ASSET_PATH_MAX 768

typedef struct {
    int found;
    char path[ASSET_PATH_MAX];
    int has_size;
    uint64_t expected_size;
    int has_sha256;
    char expected_sha256[65];
} runner_asset_t;

static const char *scenario_id_from_path(const char *path, char *out,
                                         size_t cap)
{
    const char *base = path;
    const char *dot = NULL;
    size_t len;

    for (const char *p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
            dot = NULL;
        } else if (*p == '.') {
            dot = p;
        }
    }
    len = dot != NULL && dot != base ? (size_t)(dot - base) : strlen(base);
    if (len == 0 || cap == 0) {
        return "scenario";
    }
    if (len >= cap) {
        len = cap - 1u;
    }
    memcpy(out, base, len);
    out[len] = '\0';
    return out;
}

static int parse_u64_field(const char *text, uint64_t *out)
{
    uint64_t value = 0;

    if (*text == '\0') {
        return -1;
    }
    for (size_t i = 0; text[i] != '\0'; i++) {
        unsigned digit;
        if (text[i] < '0' || text[i] > '9') {
            return -1;
        }
        digit = (unsigned)(text[i] - '0');
        if (value > (UINT64_MAX - digit) / 10u) {
            return -1;
        }
        value = value * 10u + digit;
    }
    *out = value;
    return 0;
}

static int hex_value(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

static int parse_sha_field(const char *text, char out[65])
{
    static const char digits[] = "0123456789abcdef";

    if (strlen(text) != 64u) {
        return -1;
    }
    for (size_t i = 0; i < 64u; i++) {
        int value = hex_value(text[i]);
        if (value < 0) {
            return -1;
        }
        out[i] = digits[value];
    }
    out[64] = '\0';
    return 0;
}

/* Resolved map line format:
 *   name=path
 *   name=path<TAB>size=<bytes><TAB>sha256=<hex>
 * The simple form is kept for old hand-written maps. */
static int asset_lookup(const char *assets_path, const char *name,
                        runner_asset_t *out)
{
    uint8_t *map;
    size_t map_size = 0;
    char line[2048];
    size_t name_len = strlen(name);
    size_t pos = 0;

    memset(out, 0, sizeof(*out));
    if (assets_path == NULL) {
        return 0;
    }
    map = bbc_platform_read_file(assets_path, &map_size);
    if (map == NULL) {
        return 0;
    }
    while (pos < map_size) {
        size_t len = 0;
        char *p = line;
        char *value;
        char *newline;
        char *tab;
        char *field;

        while (pos < map_size && map[pos] != '\n') {
            if (len + 1u < sizeof(line)) {
                line[len++] = (char)map[pos];
            }
            pos++;
        }
        pos++;
        line[len] = '\0';
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        newline = strchr(p, '\r');
        if (newline != NULL) {
            *newline = '\0';
        }
        if (*p == '\0' || *p == '#') {
            continue;
        }
        if (strncmp(p, name, name_len) != 0 || p[name_len] != '=') {
            continue;
        }
        out->found = 1;
        value = p + name_len + 1u;
        tab = strchr(value, '\t');
        if (tab != NULL) {
            *tab++ = '\0';
        }
        (void)bbc_snprintf(out->path, sizeof(out->path), "%s", value);
        field = tab;
        while (field != NULL && *field != '\0') {
            char *next = strchr(field, '\t');
            if (next != NULL) {
                *next++ = '\0';
            }
            if (strncmp(field, "size=", 5u) == 0) {
                if (parse_u64_field(field + 5u, &out->expected_size) == 0) {
                    out->has_size = 1;
                }
            } else if (strncmp(field, "sha256=", 7u) == 0) {
                if (parse_sha_field(field + 7u, out->expected_sha256) == 0) {
                    out->has_sha256 = 1;
                }
            }
            field = next;
        }
        break;
    }
    free(map);
    return out->found;
}

static int asset_hash_file(const char *path, uint64_t *size_out,
                           char hex_out[65])
{
    unsigned char hash[32];
    bbc_sha256_ctx_t ctx;
    size_t size = 0;
    uint8_t *data = bbc_platform_read_file(path, &size);

    if (data == NULL) {
        return -1;
    }
    bbc_sha256_init(&ctx);
    bbc_sha256_update(&ctx, data, size);
    free(data);
    bbc_sha256_final(&ctx, hash);
    bbc_sha256_hex(hash, hex_out);
    *size_out = (uint64_t)size;
    return 0;
}

/* Returns 0 when the asset matches the index, 1 when the check gives an
 * ERROR. The caller treats an absent logical name as NOT RUN. */
static int scenario_check_asset(const runner_asset_t *asset, const char *name,
                                char *detail, size_t cap)
{
    uint64_t actual_size = 0;
    char actual_hex[65];

    if (!asset->has_size && !asset->has_sha256) {
        return 0;
    }
    if (asset_hash_file(asset->path, &actual_size, actual_hex) != 0) {
        (void)bbc_snprintf(detail, cap, "cannot read asset: %s", name);
        return 1;
    }
    if (asset->has_size && actual_size != asset->expected_size) {
        (void)bbc_snprintf(detail, cap,
                           "asset mismatch: %s (size expected %llu, got %llu)",
                           name, (unsigned long long)asset->expected_size,
                           (unsigned long long)actual_size);
        return 1;
    }
    if (asset->has_sha256 &&
        strcmp(actual_hex, asset->expected_sha256) != 0) {
        (void)bbc_snprintf(detail, cap,
                           "asset mismatch: %s (sha256 expected %s, got %s)",
                           name, asset->expected_sha256, actual_hex);
        return 1;
    }
    return 0;
}

static void detail_append(char *out, size_t cap, size_t *pos,
                          const char *text)
{
    while (*text != '\0' && *pos + 1u < cap) {
        out[*pos] = *text++;
        (*pos)++;
        out[*pos] = '\0';
    }
}

static void add_missing_asset(char *detail, size_t cap, size_t *pos,
                              int *any, const char *name)
{
    if (!*any) {
        detail_append(detail, cap, pos, "required asset missing: ");
        *any = 1;
    } else {
        detail_append(detail, cap, pos, ", ");
    }
    detail_append(detail, cap, pos, name);
}

static int scenario_asset_path_cb(void *user, const char *name, char *path,
                                  size_t cap)
{
    const char *assets_path = (const char *)user;
    runner_asset_t asset;

    if (!asset_lookup(assets_path, name, &asset) || asset.path[0] == '\0')
    {
        return -1;
    }
    (void)bbc_snprintf(path, cap, "%s", asset.path);
    return 0;
}

static int run_scenarios(const bbc_platform_t *platform,
                         const char *report_path, const char *assets_path,
                         const char *const *paths, size_t path_count)
{
    static bbc_scenario_t scenario;
    runner_counts_t counts = {0, 0, 0, 0};

    for (size_t i = 0; i < path_count; i++) {
        bbc_test_context_t ctx;
        bbc_test_case_t test;
        char err[BBC_DETAIL_MAX];
        char detail[BBC_DETAIL_MAX];
        char missing_detail[BBC_DETAIL_MAX];
        char error_detail[BBC_DETAIL_MAX];
        char fallback_id[BBC_ID_MAX];

        if (bbc_scenario_load_file(paths[i], &scenario, err, sizeof(err)) !=
            0) {
            (void)bbc_snprintf(fallback_id, sizeof(fallback_id), "%s",
                               scenario_id_from_path(paths[i], fallback_id,
                                                     sizeof(fallback_id)));
            test.suite = "scenarios";
            test.id = fallback_id;
            test.tags = "scenario";
            test.fn = NULL;
            bbc_test_begin(&ctx, &test, platform->name);
            (void)bbc_snprintf(detail, sizeof(detail),
                               "scenario load error: %s", err);
            bbc_test_error(&ctx, detail);
            emit_result(platform, report_path, &ctx, &counts);
            continue;
        }

        test.suite = "scenarios";
        test.id = scenario.id;
        test.tags = scenario.tags;
        test.fn = NULL;
        bbc_test_begin(&ctx, &test, platform->name);

        missing_detail[0] = '\0';
        error_detail[0] = '\0';
        {
            size_t missing_pos = 0;
            int any_missing = 0;

            for (size_t r = 0; r < scenario.require_count; r++) {
                const char *name = scenario.requires[r];
                runner_asset_t asset;

                if (!asset_lookup(assets_path, name, &asset)) {
                    add_missing_asset(missing_detail, sizeof(missing_detail),
                                      &missing_pos, &any_missing, name);
                    continue;
                }
                if (error_detail[0] == '\0') {
                    char reason[BBC_DETAIL_MAX];
                    if (scenario_check_asset(&asset, name, reason,
                                             sizeof(reason)) != 0) {
                        (void)bbc_snprintf(error_detail,
                                           sizeof(error_detail), "%s",
                                           reason);
                    }
                }
            }
        }

        if (error_detail[0] != '\0') {
            bbc_test_error(&ctx, error_detail);
        } else if (missing_detail[0] != '\0') {
            bbc_test_not_run(&ctx, missing_detail);
        } else {
            bbc_scenario_exec_result_t status =
                bbc_scenario_execute(&scenario, scenario_asset_path_cb,
                                     (void *)assets_path, detail,
                                     sizeof(detail));
            /* A scenario that mounted an MMB must have left the file as it
             * was. */
            for (size_t k = 0; status == BBC_SCENARIO_EXEC_PASS &&
                               k < scenario.step_count; k++) {
                runner_asset_t asset;
                const bbc_scenario_step_t *step = &scenario.steps[k];

                if ((step->kind == BBC_SCENARIO_STEP_INSERT_MMC ||
                     step->kind == BBC_SCENARIO_STEP_REPLACE_MMC) &&
                    asset_lookup(assets_path, step->name, &asset) &&
                    scenario_check_asset(&asset, step->name, detail,
                                         sizeof(detail)) != 0) {
                    status = BBC_SCENARIO_EXEC_FAIL;
                }
            }
            if (scenario.known_gap[0] != '\0') {
                if (status == BBC_SCENARIO_EXEC_PASS) {
                    (void)bbc_snprintf(detail, sizeof(detail),
                                       "known gap closed, remove known_gap: %s",
                                       scenario.known_gap);
                    bbc_test_fail(&ctx, detail);
                } else {
                    (void)bbc_snprintf(detail, sizeof(detail),
                                       "known gap: %s", scenario.known_gap);
                    bbc_test_not_run(&ctx, detail);
                }
            } else if (status == BBC_SCENARIO_EXEC_PASS) {
                bbc_test_pass(&ctx, detail);
            } else if (status == BBC_SCENARIO_EXEC_FAIL) {
                bbc_test_fail(&ctx, detail);
            } else {
                bbc_test_not_run(&ctx, detail);
            }
        }
        emit_result(platform, report_path, &ctx, &counts);
    }

    emit_summary(platform, "scenarios", path_count, &counts);
    return counts.fail > 0 || counts.error > 0 ? 1 : 0;
}

int bbc_runner_main(int argc, char **argv)
{
    const char *suite_name = "phase0";
    const char *report_path = NULL;
    int list_only = 0;
    const bbc_test_suite_t *suite;
    const bbc_platform_t *platform = bbc_platform_current();
    const char *exe = (argc > 0 && argv[0] != NULL) ? argv[0] : "bbc-harness";
    runner_counts_t counts = {0, 0, 0, 0};
    const char *scenario_paths[MAX_SCENARIO_FILES];
    size_t scenario_count = 0;
    const char *assets_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--suite") == 0 && i + 1 < argc) {
            suite_name = argv[++i];
        } else if (strcmp(argv[i], "--report") == 0 && i + 1 < argc) {
            report_path = argv[++i];
        } else if (strcmp(argv[i], "--scenario") == 0 && i + 1 < argc) {
            if (scenario_count >= MAX_SCENARIO_FILES) {
                runner_puts(platform, "too many scenario files\n");
                return 2;
            }
            scenario_paths[scenario_count++] = argv[++i];
        } else if (strcmp(argv[i], "--assets") == 0 && i + 1 < argc) {
            assets_path = argv[++i];
        } else if (strcmp(argv[i], "--list") == 0) {
            list_only = 1;
        } else {
            usage(platform, exe);
            return 2;
        }
    }

    if (list_only) {
        list_suites(platform);
        return 0;
    }

    if (scenario_count > 0) {
        if (open_report_file(platform, report_path) != 0) {
            return 2;
        }
        return run_scenarios(platform, report_path, assets_path,
                             scenario_paths, scenario_count);
    }
    if (strcmp(suite_name, "scenarios") == 0) {
        runner_puts(platform, "no scenario files given\n");
        return 2;
    }

    suite = find_suite(suite_name);
    if (suite == NULL) {
        char line[256];
        (void)bbc_snprintf(line, sizeof(line), "unknown suite: %s\n",
                           suite_name);
        runner_puts(platform, line);
        return 2;
    }

    if (open_report_file(platform, report_path) != 0) {
        return 2;
    }

    for (size_t i = 0; i < suite->case_count; i++) {
        bbc_test_context_t ctx;

        bbc_test_begin(&ctx, &suite->cases[i], platform->name);
        if (suite->cases[i].fn != NULL) {
            suite->cases[i].fn(&ctx);
        }
        emit_result(platform, report_path, &ctx, &counts);
    }

    emit_summary(platform, suite->name, suite->case_count, &counts);
    return counts.fail > 0 || counts.error > 0 ? 1 : 0;
}

#ifndef BBC_PI_TARGET
int main(int argc, char **argv)
{
    return bbc_runner_main(argc, argv);
}
#endif
