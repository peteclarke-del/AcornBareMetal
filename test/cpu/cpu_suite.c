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

/* Images built by fetch.py start here, after the first ten bytes of RAM. */
#define IMAGE_BASE 0x0Au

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
    enum { ZP = IMAGE_BASE, ERROR_ADDR = ZP + 11, BASE = 0x200 };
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
    (void)!fread(g_ram + IMAGE_BASE, 1, sizeof(g_ram) - IMAGE_BASE, f);
    fclose(f);
    cpu = qe6502_setup(m->model);
    (void)qe6502_restart(&cpu);
    trap = run_trap(&cpu, qe6502_goto(&cpu, BASE), 400000000ull, &cycles);
    if (trap >= 0 && g_ram[ERROR_ADDR] == 0) {
        pass(m->name, "klaus decimal", "%llu cycles", (unsigned long long)cycles);
    } else {
        fail(m->name, "klaus decimal", "ERROR=%u N1=%02X N2=%02X DA=%02X AR=%02X",
             g_ram[ERROR_ADDR], g_ram[ZP], g_ram[ZP + 1], g_ram[ZP + 4], g_ram[ZP + 6]);
    }
}

/* Load a test that fetch.py built (NAME.bin from IMAGE_BASE, NAME.pass the
 * address of its pass trap). Returns the pass address, or -1 after printing
 * a skip. */
static long load_built(const char *dir, const cpu_model_t *m, const char *what,
                       const char *name)
{
    char path[1024];
    unsigned pass_addr = 0;
    FILE *f;

    snprintf(path, sizeof(path), "%s/%s.pass", dir, name);
    f = fopen(path, "r");
    if (f != NULL && fscanf(f, "%x", &pass_addr) != 1) {
        pass_addr = 0;
    }
    if (f != NULL) {
        fclose(f);
    }
    snprintf(path, sizeof(path), "%s.bin", name);
    memset(g_ram, 0, sizeof(g_ram));
    if (pass_addr == 0 ||
        load_file(dir, path, g_ram + IMAGE_BASE, sizeof(g_ram) - IMAGE_BASE) != 0) {
        printf("skip %-6s %-22s not built\n", m->name, what);
        g_skips++;
        return -1;
    }
    return (long)pass_addr;
}

/* Dormann's interrupt test. Any trap but the pass trap is a failure. */
static void interrupt_run(const char *dir, const cpu_model_t *m)
{
    char name[32];
    qe6502_t cpu;
    uint64_t cycles = 0;
    long pass_addr;
    long trap;
    int cmos = m->model != qe6502_model_nmos;

    snprintf(name, sizeof(name), "interrupt%d", cmos);
    pass_addr = load_built(dir, m, "klaus interrupt", name);
    if (pass_addr < 0) {
        return;
    }
    g_feedback = 1;
    cpu = qe6502_setup(m->model);
    (void)qe6502_restart(&cpu);
    trap = run_trap(&cpu, qe6502_goto(&cpu, 0x0400), 100000000ull, &cycles);
    g_feedback = 0;
    /* I_src at 0x203 holds the interrupts still owed: none on the CMOS
     * parts, the masked BRK on NMOS. */
    if (trap == pass_addr && g_ram[0x203] == (cmos ? 0u : 1u)) {
        pass(m->name, "klaus interrupt", "%llu cycles", (unsigned long long)cycles);
    } else {
        fail(m->name, "klaus interrupt", "trapped at %04lX, pass is %04lX", trap,
             pass_addr);
        for (unsigned i = 0; i < 16; i++) {
            printf(" %04X", g_trail[(g_trail_n + i) & 15u]);
        }
        printf("\n");
    }
}

/* The 65C02 extended test built without the Rockwell bit instructions, WAI
 * and STP, for the 65SC12: those opcodes are NOPs there. */
static void extended_nobit_run(const char *dir, const cpu_model_t *m)
{
    qe6502_t cpu;
    uint64_t cycles = 0;
    long pass_addr = load_built(dir, m, "klaus extended (no bits)", "extended1");
    long trap;

    if (pass_addr < 0) {
        return;
    }
    cpu = qe6502_setup(m->model);
    (void)qe6502_restart(&cpu);
    trap = run_trap(&cpu, qe6502_goto(&cpu, 0x0400), 200000000ull, &cycles);
    if (trap == pass_addr) {
        pass(m->name, "klaus extended (no bits)", "%llu cycles",
             (unsigned long long)cycles);
    } else {
        fail(m->name, "klaus extended (no bits)", "trapped at %04lX", trap);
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
        if (m->model == qe6502_model_wdc) {
            klaus_run(dir, m, "klaus 65c02 extended",
                      "klaus.git/bin_files/65C02_extended_opcodes_test.bin",
                      0x24F1u, 200000000ull);
        } else if (m->model == qe6502_model_65c12) {
            extended_nobit_run(dir, m);
        }
    }
    return g_failures != 0;
}
