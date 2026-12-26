/* CPU conformance runner for the qe6502 core.
 *
 * Runs third-party test material fetched by tools/cpu/fetch.py against each
 * control store the machines use. Memory is flat RAM; the loop is the same
 * tick loop the machines run.
 *
 *   cpu_suite DIR       DIR is build/cpu-tests
 *
 * Exit status: 0 all pass or skipped, 1 a failure.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <qe6502/qe6502.h>

typedef struct {
    const char *name;
    uint8_t model;
    const char *machines;
} cpu_model_t;

static const cpu_model_t k_models[] = {
    { "nmos",  qe6502_model_nmos,  "BBC B, B+, Electron (NMOS 6502)" },
    { "65c12", qe6502_model_65c12, "BBC Master 128 (65SC12)" },
    { "wdc",   qe6502_model_wdc,   "Tube 65C02 and 65C102" },
};
#define N_MODELS (sizeof(k_models) / sizeof(k_models[0]))

static uint8_t g_ram[0x10000];
static int g_failures;
static int g_skips;

static void fail(const char *model, const char *what, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

static void fail(const char *model, const char *what, const char *fmt, ...)
{
    va_list ap;

    printf("FAIL %-6s %-22s ", model, what);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    g_failures++;
}

static void pass(const char *model, const char *what, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

static void pass(const char *model, const char *what, const char *fmt, ...)
{
    va_list ap;

    printf("ok   %-6s %-22s ", model, what);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

static int load_file(const char *dir, const char *rel, uint8_t *dst, size_t n)
{
    char path[1024];
    FILE *f;
    size_t got;

    snprintf(path, sizeof(path), "%s/%s", dir, rel);
    f = fopen(path, "rb");
    if (f == NULL) {
        return -1;
    }
    got = fread(dst, 1, n, f);
    fclose(f);
    return got == n ? 0 : -1;
}

/* Run a program image until it loops on one address (Dormann's trap
 * convention), a JAM, or the cycle limit. Returns the trap address, or -1. */
static long run_trap(qe6502_t *cpu, qe6502_tick_t tick, uint64_t limit,
                     uint64_t *cycles)
{
    uint32_t prev = 0x10000u;
    uint64_t n = 0;

    for (;;) {
        uint8_t data;

        if (qe6502_is_fetch(tick)) {
            if (tick.address == prev) {
                *cycles = n;
                return tick.address;
            }
            prev = tick.address;
        }
        if (qe6502_is_jammed(tick) || n >= limit) {
            *cycles = n;
            return -1;
        }
        if (qe6502_is_write(tick)) {
            g_ram[tick.address] = tick.bus;
            data = tick.bus;
        } else {
            data = g_ram[tick.address];
        }
        tick = qe6502_tick(cpu, data);
        n++;
    }
}

static void klaus_run(const char *dir, const cpu_model_t *m, const char *what,
                      const char *file, uint16_t success, uint64_t limit)
{
    qe6502_t cpu;
    uint64_t cycles = 0;
    long trap;

    if (load_file(dir, file, g_ram, sizeof(g_ram)) != 0) {
        printf("skip %-6s %-22s %s not fetched\n", m->name, what, file);
        g_skips++;
        return;
    }
    cpu = qe6502_setup(m->model);
    (void)qe6502_restart(&cpu);
    trap = run_trap(&cpu, qe6502_goto(&cpu, 0x0400), limit, &cycles);
    if (trap == success) {
        pass(m->name, what, "%llu cycles", (unsigned long long)cycles);
    } else {
        fail(m->name, what, "trapped at %04lX after %llu cycles", trap,
             (unsigned long long)cycles);
    }
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "build/cpu-tests";
    size_t i;

    for (i = 0; i < N_MODELS; i++) {
        const cpu_model_t *m = &k_models[i];

        klaus_run(dir, m, "klaus functional",
                  "klaus.git/bin_files/6502_functional_test.bin", 0x3469u,
                  200000000ull);
    }
    return g_failures != 0;
}
