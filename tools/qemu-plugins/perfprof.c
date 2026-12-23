/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * QEMU TCG plugin that counts guest instructions per emulated field.
 *
 * The Pi image calls bbc_perf_mark once at the start of every field. The
 * plugin adds up the instructions of every translation block it runs and
 * records the total each time the marker block runs. Under -icount the
 * guest executes the same instructions every run, so the counts are stable
 * where QEMU's wall-clock speed is not.
 *
 * Options (plugin arguments, key=value):
 *   mark=HEX      address of bbc_perf_mark
 *   start=N       first field to measure (earlier fields are warm-up)
 *   end=N         one past the last field to measure
 *   out=PATH      result file; QEMU exits when it is written
 *   progress=PATH rewritten every 10 fields with the field number reached
 *
 * Result file: "F <field> <instructions>" for each measured field, then
 * "T <block address> <instructions in block> <runs>" for each block run
 * during the window.
 */
#include <glib.h>
#include <inttypes.h>
#include <qemu-plugin.h>
#include <stdio.h>
#include <stdlib.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

typedef struct {
    uint64_t pc;
    uint32_t n;
    uint64_t runs;
} block_t;

static GHashTable *blocks;
static uint64_t mark_pc, total, start_field = 10, end_field = 20, seen;
static uint64_t *marks;
static const char *out_path = "perf.txt";
static const char *progress_path;

static void clear_runs(gpointer key, gpointer value, gpointer user)
{
    ((block_t *)value)->runs = 0;
}

static void write_progress(void)
{
    FILE *f = fopen(progress_path, "w");

    if (f != NULL) {
        fprintf(f, "%" PRIu64 "\n", seen);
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
    for (uint64_t i = start_field; i < end_field; i++) {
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

    total += b->n;
    b->runs++;
    if (b->pc == mark_pc) {
        marks[seen] = total;
        if (seen == start_field) {
            g_hash_table_foreach(blocks, clear_runs, NULL);
        }
        seen++;
        if (progress_path != NULL && seen % 10 == 0) {
            write_progress();
        }
        if (seen == end_field + 1) {
            dump();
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
            } else if (!g_strcmp0(kv[0], "start")) {
                start_field = strtoull(kv[1], NULL, 10);
            } else if (!g_strcmp0(kv[0], "end")) {
                end_field = strtoull(kv[1], NULL, 10);
            } else if (!g_strcmp0(kv[0], "out")) {
                out_path = g_strdup(kv[1]);
            } else if (!g_strcmp0(kv[0], "progress")) {
                progress_path = g_strdup(kv[1]);
            }
        }
        g_strfreev(kv);
    }
    if (mark_pc == 0 || end_field <= start_field) {
        return -1;
    }
    marks = g_new0(uint64_t, end_field + 2);
    qemu_plugin_register_vcpu_tb_trans_cb(id, block_translated);
    return 0;
}
