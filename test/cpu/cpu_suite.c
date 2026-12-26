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

#include "acorn_cpu.h"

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
/* Dormann's interrupt test drives IRQ (bit 0) and NMI (bit 1) from a byte at
 * this address, high asserted. */
#define FEEDBACK 0xBFFCu

static int g_feedback;
static uint16_t g_trail[16];
static unsigned g_trail_n;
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
    int last_irq = -1;
    int last_nmi = -1;

    for (;;) {
        uint8_t data;

        if (g_feedback) {
            acorn_cpu_irq_level(cpu, &last_irq, (g_ram[FEEDBACK] & 1u) != 0u);
            acorn_cpu_nmi_level(cpu, &last_nmi, (g_ram[FEEDBACK] & 2u) != 0u);
        }

        if (qe6502_is_fetch(tick)) {
            if (tick.address == prev) {
                *cycles = n;
                return tick.address;
            }
            prev = tick.address;
            g_trail[g_trail_n++ & 15u] = tick.address;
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

/* Dormann's decimal test, built by fetch.py. It leaves 0 in ERROR when every
 * ADC and SBC result matches; the image is placed at 0x200. */
static void decimal_run(const char *dir, const cpu_model_t *m)
{
    enum { ERROR_ADDR = 0x0B, BASE = 0x200 };
    char file[64];
    qe6502_t cpu;
    uint64_t cycles = 0;
    long trap;
    FILE *f;
    char path[1024];

    snprintf(file, sizeof(file), "decimal%d.bin",
             m->model == qe6502_model_nmos ? 0 : 1);
    snprintf(path, sizeof(path), "%s/%s", dir, file);
    memset(g_ram, 0, sizeof(g_ram));
    f = fopen(path, "rb");
    if (f == NULL) {
        printf("skip %-6s %-22s %s not built\n", m->name, "klaus decimal", file);
        g_skips++;
        return;
    }
    (void)!fread(g_ram + BASE, 1, sizeof(g_ram) - BASE, f);
    fclose(f);
    cpu = qe6502_setup(m->model);
    (void)qe6502_restart(&cpu);
    trap = run_trap(&cpu, qe6502_goto(&cpu, BASE), 400000000ull, &cycles);
    if (trap >= 0 && g_ram[ERROR_ADDR] == 0) {
        pass(m->name, "klaus decimal", "%llu cycles", (unsigned long long)cycles);
    } else {
        fail(m->name, "klaus decimal", "ERROR=%u N1=%02X N2=%02X DA=%02X AR=%02X",
             g_ram[ERROR_ADDR], g_ram[0], g_ram[1], g_ram[4], g_ram[6]);
    }
}

/* Dormann's interrupt test. The pass trap's address is recorded by fetch.py;
 * any other trap is a failure. */
static void interrupt_run(const char *dir, const cpu_model_t *m)
{
    char path[1024];
    qe6502_t cpu;
    uint64_t cycles = 0;
    unsigned pass_addr = 0;
    long trap;
    int cmos = m->model != qe6502_model_nmos;
    FILE *f;

    snprintf(path, sizeof(path), "%s/interrupt%d.pass", dir, cmos);
    f = fopen(path, "r");
    if (f == NULL || fscanf(f, "%x", &pass_addr) != 1) {
        printf("skip %-6s %-22s not built\n", m->name, "klaus interrupt");
        g_skips++;
        if (f != NULL) {
            fclose(f);
        }
        return;
    }
    fclose(f);
    snprintf(path, sizeof(path), "interrupt%d.bin", cmos);
    memset(g_ram, 0, sizeof(g_ram));
    if (load_file(dir, path, g_ram + 0x200, sizeof(g_ram) - 0x200) != 0) {
        printf("skip %-6s %-22s not built\n", m->name, "klaus interrupt");
        g_skips++;
        return;
    }
        g_feedback = 1;
    cpu = qe6502_setup(m->model);
    (void)qe6502_restart(&cpu);
    trap = run_trap(&cpu, qe6502_goto(&cpu, 0x0400), 100000000ull, &cycles);
    g_feedback = 0;
    /* I_src at 0x203 holds the interrupts still owed: none on the CMOS
     * parts, the masked BRK on NMOS. */
    if (trap == (long)pass_addr && g_ram[0x203] == (cmos ? 0u : 1u)) {
        pass(m->name, "klaus interrupt", "%llu cycles", (unsigned long long)cycles);
    } else {
        fail(m->name, "klaus interrupt", "trapped at %04lX, pass is %04X", trap,
             pass_addr);
        for (unsigned i = 0; i < 16; i++) {
            printf(" %04X", g_trail[(g_trail_n + i) & 15u]);
        }
        printf("\n");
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
        decimal_run(dir, m);
        interrupt_run(dir, m);
    }
    return g_failures != 0;
}
