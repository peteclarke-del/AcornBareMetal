/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * QEMU TCG plugin that counts guest instructions per emulated field.
 *
 * The Pi image calls bbc_perf_mark once at the start of every field, on
 * core 0, which runs the emulator. The plugin adds up the instructions of
 * every translation block core 0 runs (the other cores carry the card jobs
 * and are idle or waiting) and records the total each time the marker block
 * runs. Under -icount the guest executes the same instructions every run, so
 * the counts are stable where QEMU's wall-clock speed is not.
 *
 * Options (plugin arguments, key=value):
 *   mark=HEX      address of bbc_perf_mark
 *   warm=N        fields to skip before the window
 *   window=N      fields to measure
 *   trigger=PATH  start counting warm-up fields at the first field that
 *                 begins with this file in place (default: the first field)
 *   out=PATH      result file; QEMU exits when it is written
 *   progress=PATH rewritten every 5 fields with "<fields seen> <fields
 *                 since the trigger, or -1>"
 *
 * Result file: "F <field> <instructions>" for each measured field, with
 * fields counted from the trigger, then "T <block address> <instructions
 * in block> <runs>" for each block run during the window.
 */
#include <glib.h>
#include <inttypes.h>
#include <qemu-plugin.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

typedef struct {
    uint64_t pc;
    uint32_t n;
    uint64_t runs;
} block_t;

static GHashTable *blocks;
static uint64_t mark_pc, total, warm = 10, window = 10, seen;
static int64_t trigger_field = -1;
static uint64_t *marks;
static const char *out_path = "perf.txt";
static const char *progress_path;
static const char *trigger_path;

static void clear_runs(gpointer key, gpointer value, gpointer user)
{
    ((block_t *)value)->runs = 0;
}

static void write_progress(void)
{
    FILE *f = fopen(progress_path, "w");

    if (f != NULL) {
        fprintf(f, "%" PRIu64 " %" PRId64 "\n", seen,
                trigger_field < 0 ? -1 : (int64_t)seen - trigger_field);
        fclose(f);
    }
}

static void dump(void)
{
    GHashTableIter it;
    gpointer key, value;
    FILE *f = fopen(out_path, "w");

    if (f == NULL) {
        exit(1);
    }
    for (uint64_t i = warm; i < warm + window; i++) {
        fprintf(f, "F %" PRIu64 " %" PRIu64 "\n", i, marks[i + 1] - marks[i]);
    }
    g_hash_table_iter_init(&it, blocks);
    while (g_hash_table_iter_next(&it, &key, &value)) {
        block_t *b = value;

        if (b->runs != 0) {
            fprintf(f, "T %" PRIx64 " %u %" PRIu64 "\n", b->pc, b->n, b->runs);
        }
    }
    fclose(f);
    exit(0);
}

static void block_run(unsigned vcpu, void *data)
{
    block_t *b = data;

    if (vcpu != 0) {
        return;
    }
    total += b->n;
    b->runs++;
    if (b->pc == mark_pc) {
        if (trigger_field < 0 &&
            (trigger_path == NULL || access(trigger_path, F_OK) == 0)) {
            trigger_field = (int64_t)seen;
        }
        if (trigger_field >= 0) {
            uint64_t rel = seen - (uint64_t)trigger_field;

            marks[rel] = total;
            if (rel == warm) {
                g_hash_table_foreach(blocks, clear_runs, NULL);
            }
            if (rel == warm + window) {
                dump();
            }
        }
        seen++;
        if (progress_path != NULL && seen % 5 == 0) {
            write_progress();
        }
    }
}

static void block_translated(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    uint64_t pc = qemu_plugin_tb_vaddr(tb);
    uint32_t n = qemu_plugin_tb_n_insns(tb);
    gpointer key = (gpointer)(uintptr_t)(pc ^ ((uint64_t)n << 56));
    block_t *b = g_hash_table_lookup(blocks, key);

    if (b == NULL) {
        b = g_new0(block_t, 1);
        b->pc = pc;
        b->n = n;
        g_hash_table_insert(blocks, key, b);
    }
    qemu_plugin_register_vcpu_tb_exec_cb(tb, block_run, QEMU_PLUGIN_CB_NO_REGS,
                                         b);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,
                                           const qemu_info_t *info, int argc,
                                           char **argv)
{
    blocks = g_hash_table_new(NULL, NULL);
    for (int i = 0; i < argc; i++) {
        gchar **kv = g_strsplit(argv[i], "=", 2);

        if (kv[0] != NULL && kv[1] != NULL) {
            if (!g_strcmp0(kv[0], "mark")) {
                mark_pc = strtoull(kv[1], NULL, 16);
            } else if (!g_strcmp0(kv[0], "warm")) {
                warm = strtoull(kv[1], NULL, 10);
            } else if (!g_strcmp0(kv[0], "window")) {
                window = strtoull(kv[1], NULL, 10);
            } else if (!g_strcmp0(kv[0], "trigger")) {
                trigger_path = g_strdup(kv[1]);
            } else if (!g_strcmp0(kv[0], "out")) {
                out_path = g_strdup(kv[1]);
            } else if (!g_strcmp0(kv[0], "progress")) {
                progress_path = g_strdup(kv[1]);
            }
        }
        g_strfreev(kv);
    }
    if (mark_pc == 0 || window == 0) {
        return -1;
    }
    marks = g_new0(uint64_t, warm + window + 1);
    qemu_plugin_register_vcpu_tb_trans_cb(id, block_translated);
    return 0;
}
