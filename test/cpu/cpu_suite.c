/* CPU conformance runner for the qe6502 core.
 *
 * Runs third-party test material against each control store the machines use.
 * Memory is flat RAM; the loop is the same tick loop the machines run.
 *
 *   cpu_suite unit IMAGES VECTORS
 *       the vendored program images and single-step vectors; needs no network
 *   cpu_suite full DIR [-v]
 *       DIR is build/cpu-tests, filled by tools/cpu/fetch.py: the same images,
 *       built from Dormann's sources, and the complete Harte sets
 *
 * Exit status: 0 when every check passed, 1 on a failure, a missing input or
 * a run that checked nothing.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <qe6502/qe6502.h>

#include "acorn_cpu.h"
#include "json_mini.h"
#include "vectors.h"

typedef struct {
    const char *name;
    uint8_t model;
    const char *machines;
    const char *harte; /* SingleStepTests set that matches the model */
    unsigned vectors;  /* tests in the vendored vector file, 0 for none yet */
    unsigned long harte_tests; /* tests in the complete Harte set */
} cpu_model_t;

static const cpu_model_t k_models[] = {
    { "nmos",  qe6502_model_nmos,  "BBC B, B+, Electron (NMOS 6502)", "6502", 756, 2560000ul },
    { "65c12", qe6502_model_65c12, "BBC Master 128 (65SC12)", "synertek65c02", 156, 2560000ul },
    { "rw",    qe6502_model_rw,    "none: Rockwell R65C02", "rockwell65c02", 92, 2560000ul },
    { "wdc",   qe6502_model_wdc,   "Tube 65C02 and 65C102", "wdc65c02", 88, 2540000ul },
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
static unsigned long g_checks;
static unsigned long g_tests;

static void fail(const char *model, const char *what, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

static void fail(const char *model, const char *what, const char *fmt, ...)
{
    va_list ap;

    g_checks++;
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

    g_checks++;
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
        fail(m->name, what, "%s is missing", file);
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

/* Dormann's decimal test. It leaves 0 in ERROR when every ADC and SBC result
 * matches; the image is placed at 0x200. */
static void decimal_run(const char *dir, const cpu_model_t *m)
{
    enum { ZP = IMAGE_BASE, ERROR_ADDR = ZP + 11, BASE = 0x200 };
    char file[64];
    qe6502_t cpu;
    uint64_t cycles = 0;
    long trap;

    snprintf(file, sizeof(file), "decimal%d.bin",
             m->model == qe6502_model_nmos ? 0 : 1);
    memset(g_ram, 0, sizeof(g_ram));
    if (load_file(dir, file, g_ram + IMAGE_BASE, sizeof(g_ram) - IMAGE_BASE) != 0) {
        fail(m->name, "klaus decimal", "%s is missing", file);
        return;
    }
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

/* Load a built test (NAME.bin from IMAGE_BASE, NAME.pass the address of its
 * pass trap). Returns the pass address, or -1 after reporting the failure. */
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
        fail(m->name, what, "%s.bin or %s.pass is missing", name, name);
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

/* Single-step tests: one instruction per case, with the registers, RAM and
 * every bus cycle before and after. The files come from harte.git.
 *
 * Differences from the reference that are understood are listed by
 * lenient_mode, and each is relaxed only as far as the difference goes. */
enum {
    EXACT = 0,
    AFTER_JAM,  /* the reference runs on after a JAM; the core halts */
    NOP_ONLY,   /* the reference has a longer NOP; the core a 1-byte one */
    DUMMY_ADDR  /* decimal-mode extra cycle reads another dummy address */
};

static int lenient_mode(const char *set, unsigned op)
{
    if (strcmp(set, "6502") == 0 && (op & 0x0Fu) == 2 &&
        op != 0x82 && op != 0xA2 && op != 0xC2 && op != 0xE2) {
        return AFTER_JAM;
    }
    if (strcmp(set, "synertek65c02") == 0) {
        if ((op & 0x0Fu) == 0x07 || (op & 0x0Fu) == 0x0F || op == 0x5C ||
            op == 0xCB || op == 0xDB) {
            return NOP_ONLY;
        }
        if (op == 0x69) {
            return DUMMY_ADDR;
        }
    }
    return EXACT;
}

static void parse_state(jp_t *j, cpu_state_t *st)
{
    char key[16];

    st->nram = 0;
    jp_need(j, '{');
    while (!j->bad && !jp_eat(j, '}')) {
        jp_str(j, key, sizeof(key));
        jp_need(j, ':');
        if (strcmp(key, "pc") == 0) {
            st->pc = (uint16_t)jp_int(j);
        } else if (strcmp(key, "s") == 0) {
            st->s = (uint8_t)jp_int(j);
        } else if (strcmp(key, "a") == 0) {
            st->a = (uint8_t)jp_int(j);
        } else if (strcmp(key, "x") == 0) {
            st->x = (uint8_t)jp_int(j);
        } else if (strcmp(key, "y") == 0) {
            st->y = (uint8_t)jp_int(j);
        } else if (strcmp(key, "p") == 0) {
            st->p = (uint8_t)jp_int(j);
        } else if (strcmp(key, "ram") == 0) {
            jp_need(j, '[');
            while (!j->bad && !jp_eat(j, ']')) {
                long a;
                long v;

                jp_need(j, '[');
                a = jp_int(j);
                jp_need(j, ',');
                v = jp_int(j);
                jp_need(j, ']');
                if (st->nram < 64) {
                    st->ram[st->nram].addr = (uint16_t)a;
                    st->ram[st->nram].value = (uint8_t)v;
                    st->nram++;
                }
                jp_eat(j, ',');
            }
        } else {
            jp_skip(j);
        }
        jp_eat(j, ',');
    }
}

static void parse_cycles(jp_t *j, step_test_t *t)
{
    t->ncycles = 0;
    jp_need(j, '[');
    while (!j->bad && !jp_eat(j, ']')) {
        char kind[8];
        long a;
        long v;

        jp_need(j, '[');
        a = jp_int(j);
        jp_need(j, ',');
        jp_ws(j);
        if (j->p < j->end && *j->p == 'n') {
            jp_skip(j); /* null: the reference leaves the value open */
            v = -1;
        } else {
            v = jp_int(j);
        }
        jp_need(j, ',');
        jp_str(j, kind, sizeof(kind));
        jp_need(j, ']');
        if (t->ncycles < MAX_CYCLES) {
            t->cycles[t->ncycles].addr = (uint16_t)a;
            t->cycles[t->ncycles].value = (uint8_t)v;
            t->cycles[t->ncycles].any = v < 0;
            t->cycles[t->ncycles].write = kind[0] == 'w';
            t->ncycles++;
        }
        jp_eat(j, ',');
    }
}

static void parse_test(jp_t *j, step_test_t *t)
{
    char key[16];
    char name[64];

    jp_need(j, '{');
    while (!j->bad && !jp_eat(j, '}')) {
        jp_str(j, key, sizeof(key));
        jp_need(j, ':');
        if (strcmp(key, "initial") == 0) {
            parse_state(j, &t->init);
        } else if (strcmp(key, "final") == 0) {
            parse_state(j, &t->fin);
        } else if (strcmp(key, "cycles") == 0) {
            parse_cycles(j, t);
        } else if (strcmp(key, "name") == 0) {
            jp_str(j, name, sizeof(name));
        } else {
            jp_skip(j);
        }
        jp_eat(j, ',');
    }
}

/* Run one test; returns 0 on a match, else a short reason in why. */
static int step_run(const cpu_model_t *m, const step_test_t *t, int mode,
                    char *why, size_t why_n)
{
    static uint16_t written[MAX_CYCLES];
    qe6502_t cpu;
    qe6502_tick_t tick;
    unsigned nwritten = 0;
    int i;

    for (i = 0; i < t->init.nram; i++) {
        g_ram[t->init.ram[i].addr] = t->init.ram[i].value;
    }
    cpu = qe6502_setup(m->model);
    (void)qe6502_restart(&cpu);
    qe6502_set_a(&cpu, t->init.a);
    qe6502_set_x(&cpu, t->init.x);
    qe6502_set_y(&cpu, t->init.y);
    qe6502_set_s(&cpu, t->init.s);
    qe6502_set_p(&cpu, t->init.p);
    tick = qe6502_goto(&cpu, t->init.pc);
    why[0] = 0;
    if (mode == NOP_ONLY) {
        /* Only that the instruction ends and changes no register. */
        for (i = 0; i < 8 && (i == 0 || !qe6502_is_fetch(tick)); i++) {
            tick = qe6502_tick(&cpu, g_ram[tick.address]);
        }
        if (!qe6502_is_fetch(tick) || qe6502_get_a(&cpu) != t->init.a ||
            qe6502_get_x(&cpu) != t->init.x || qe6502_get_y(&cpu) != t->init.y ||
            qe6502_get_s(&cpu) != t->init.s ||
            (qe6502_get_p(&cpu) & 0xCFu) != (t->init.p & 0xCFu)) {
            snprintf(why, why_n, "an undefined opcode changed a register");
        }
        goto restore;
    }
    for (i = 0; i < t->ncycles && why[0] == 0; i++) {
        const cycle_t *c = &t->cycles[i];
        uint8_t data;

        if (qe6502_is_jammed(tick)) {
            if (mode == AFTER_JAM) {
                goto restore;
            }
            snprintf(why, why_n, "jammed in cycle %d", i + 1);
            break;
        }
        if (i > 0 && qe6502_is_fetch(tick)) {
            snprintf(why, why_n, "cycle %d fetches an opcode, expected %d cycles",
                     i + 1, t->ncycles);
            break;
        }
        if (qe6502_is_write(tick)) {
            data = tick.bus;
            g_ram[tick.address] = data;
            written[nwritten++ & (MAX_CYCLES - 1)] = tick.address;
        } else {
            data = g_ram[tick.address];
        }
        if (mode == DUMMY_ADDR && i == t->ncycles - 1 && !c->write &&
            !qe6502_is_write(tick)) {
            tick = qe6502_tick(&cpu, data);
            continue; /* the extra read's address is not compared */
        }
        if (tick.address != c->addr ||
            (qe6502_is_write(tick) != 0) != (c->write != 0) ||
            (data != c->value && !c->any)) {
            snprintf(why, why_n, "cycle %d: %s %04X=%02X, expected %s %04X=%02X",
                     i + 1, qe6502_is_write(tick) ? "write" : "read",
                     tick.address, data, c->write ? "write" : "read", c->addr,
                     c->value);
            break;
        }
        tick = qe6502_tick(&cpu, data);
    }
    if (why[0] == 0 && !qe6502_is_fetch(tick)) {
        snprintf(why, why_n, "still executing after %d cycles", t->ncycles);
    }
    if (why[0] == 0) {
        const cpu_state_t *f = &t->fin;
        uint8_t p = qe6502_get_p(&cpu);

        if (tick.address != f->pc) {
            snprintf(why, why_n, "pc %04X, expected %04X", tick.address, f->pc);
        } else if (qe6502_get_a(&cpu) != f->a || qe6502_get_x(&cpu) != f->x ||
                   qe6502_get_y(&cpu) != f->y || qe6502_get_s(&cpu) != f->s) {
            snprintf(why, why_n, "a/x/y/s %02X/%02X/%02X/%02X, expected %02X/%02X/%02X/%02X",
                     qe6502_get_a(&cpu), qe6502_get_x(&cpu), qe6502_get_y(&cpu),
                     qe6502_get_s(&cpu), f->a, f->x, f->y, f->s);
        } else if ((p & 0xCFu) != (f->p & 0xCFu)) {
            snprintf(why, why_n, "p %02X, expected %02X", p, f->p);
        }
    }
    if (why[0] == 0) {
        for (i = 0; i < t->fin.nram; i++) {
            if (g_ram[t->fin.ram[i].addr] != t->fin.ram[i].value) {
                snprintf(why, why_n, "ram %04X=%02X, expected %02X",
                         t->fin.ram[i].addr, g_ram[t->fin.ram[i].addr],
                         t->fin.ram[i].value);
                break;
            }
        }
    }
restore:
    /* Put RAM back to zero for the next test. */
    for (i = 0; i < t->init.nram; i++) {
        g_ram[t->init.ram[i].addr] = 0;
    }
    for (i = 0; i < t->fin.nram; i++) {
        g_ram[t->fin.ram[i].addr] = 0;
    }
    for (i = 0; i < (int)nwritten && i < MAX_CYCLES; i++) {
        g_ram[written[i]] = 0;
    }
    return why[0] != 0;
}

static char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    char *buf;
    long len;

    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)len + 1);
    if (buf != NULL && fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    if (buf != NULL) {
        *n = (size_t)len;
    }
    return buf;
}

/* Run every opcode file of the model's set. A test is a pass only if the
 * registers, RAM and every bus cycle match, and the set must be complete. */
static void harte_run(const char *dir, const cpu_model_t *m, int verbose)
{
    static step_test_t t;
    char what[48];
    unsigned op;
    unsigned files = 0;
    unsigned long total = 0;
    unsigned long bad_total = 0;
    unsigned bad_ops = 0;
    unsigned known_ops = 0;

    snprintf(what, sizeof(what), "harte %s", m->harte);
    for (op = 0; op < 256; op++) {
        char path[1024];
        size_t n;
        char *buf;
        jp_t j;
        int mode = lenient_mode(m->harte, op);
        unsigned long bad = 0;
        unsigned long count = 0;
        char first[160] = "";
        char why[160];

        snprintf(path, sizeof(path), "%s/harte.git/%s/v1/%02x.json", dir,
                 m->harte, op);
        buf = slurp(path, &n);
        if (buf == NULL || n == 0) { /* WAI and STP cannot be single-stepped */
            free(buf);
            if (m->model != qe6502_model_wdc || (op != 0xCB && op != 0xDB)) {
                fail(m->name, what, "%02X.json is missing", op);
            }
            continue;
        }
        files++;
        known_ops += mode != EXACT;
        j.p = buf;
        j.end = buf + n;
        j.bad = 0;
        jp_need(&j, '[');
        while (!j.bad && !jp_eat(&j, ']')) {
            memset(&t, 0, sizeof(t));
            parse_test(&j, &t);
            jp_eat(&j, ',');
            if (j.bad) {
                break;
            }
            count++;
            if (step_run(m, &t, mode, why, sizeof(why))) {
                if (bad++ == 0) {
                    snprintf(first, sizeof(first), "%s", why);
                }
            }
        }
        if (j.bad) {
            printf("FAIL %-6s %-22s %02X.json does not parse\n", m->name, what, op);
            g_failures++;
        }
        free(buf);
        total += count;
        if (bad != 0) {
            bad_total += bad;
            bad_ops++;
            g_failures++;
            if (verbose || bad_ops <= 12) {
                printf("FAIL %-6s %-22s %02X %lu/%lu: %s\n", m->name, what, op,
                       bad, count, first);
            }
        }
    }
    g_tests += total;
    if (total != m->harte_tests) {
        fail(m->name, what, "%lu tests, expected %lu", total, m->harte_tests);
    } else if (bad_ops == 0) {
        pass(m->name, what, "%u opcodes, %lu tests, %u relaxed opcodes", files,
             total, known_ops);
    } else {
        printf("FAIL %-6s %-22s %u of %u opcodes differ (%lu tests)\n", m->name,
               what, bad_ops, files, bad_total);
    }
}

/* Run the vendored vector file for the model: every line must parse, and the
 * count must match, so a truncated or missing file fails. */
static void vector_run(const char *vecdir, const cpu_model_t *m)
{
    static step_test_t t;
    char what[48];
    char path[1024];
    char line[2048];
    char first[160] = "";
    char why[160];
    unsigned long count = 0;
    unsigned long bad = 0;
    unsigned seen[256] = {0};
    unsigned ops = 0;
    unsigned op;
    FILE *f;

    snprintf(what, sizeof(what), "vectors %s", m->harte);
    snprintf(path, sizeof(path), "%s/%s.vec", vecdir, m->harte);
    f = fopen(path, "r");
    if (f == NULL) {
        fail(m->name, what, "%s is missing", path);
        return;
    }
    while (fgets(line, sizeof(line), f) != NULL) {
        if (line[0] == '#') {
            continue;
        }
        memset(&t, 0, sizeof(t));
        if (vec_parse(line, &t, &op) != 0) {
            fail(m->name, what, "line %lu does not parse", count + 1);
            fclose(f);
            return;
        }
        count++;
        ops += seen[op & 0xFFu]++ == 0;
        if (step_run(m, &t, lenient_mode(m->harte, op), why, sizeof(why))) {
            if (bad++ == 0) {
                snprintf(first, sizeof(first), "%02X: %s", op, why);
            }
        }
    }
    fclose(f);
    g_tests += count;
    if (count != m->vectors) {
        fail(m->name, what, "%lu tests, expected %u", count, m->vectors);
    } else if (bad != 0) {
        fail(m->name, what, "%lu of %lu differ, first %s", bad, count, first);
    } else {
        pass(m->name, what, "%u opcodes, %lu tests", ops, count);
    }
}

/* Bus traces of the interrupt sequences and the JMP (ind) page wrap, which
 * Harte's sets do not cover. A trace entry is the bus address, with bit 16
 * set for a write. */
#define TW 0x10000u

static void trace_run(qe6502_t *cpu, uint16_t pc, unsigned n,
                      uint32_t *out, int irq, int nmi)
{
    qe6502_tick_t tick;
    unsigned i;

    tick = qe6502_goto(cpu, pc);
    qe6502_irq_assert(cpu, (uint8_t)irq);
    qe6502_nmi_assert(cpu, (uint8_t)nmi);
    for (i = 0; i < n; i++) {
        uint8_t data;

        out[i] = tick.address | (qe6502_is_write(tick) ? TW : 0u);
        if (qe6502_is_write(tick)) {
            g_ram[tick.address] = tick.bus;
            data = tick.bus;
        } else {
            data = g_ram[tick.address];
        }
        tick = qe6502_tick(cpu, data);
    }
}

static int trace_same(const uint32_t *got, const uint32_t *want, unsigned n)
{
    return memcmp(got, want, n * sizeof(*got)) == 0;
}

static void bus_run(const cpu_model_t *m)
{
    static const uint32_t brk[] = { 0x200, 0x201, TW | 0x1FF, TW | 0x1FE,
                                    TW | 0x1FD, 0xFFFE, 0xFFFF, 0x300 };
    static const uint32_t irq[] = { 0x200, 0x201, 0x201, 0x201, TW | 0x1FF,
                                    TW | 0x1FE, TW | 0x1FD, 0xFFFE, 0xFFFF,
                                    0x300 };
    static const uint32_t nmi[] = { 0x200, 0x201, 0x201, 0x201, TW | 0x1FF,
                                    TW | 0x1FE, TW | 0x1FD, 0xFFFA, 0xFFFB,
                                    0x400 };
    uint32_t got[16];
    qe6502_t cpu;
    int cmos = m->model != qe6502_model_nmos;
    int ok;

    memset(g_ram, 0xEA, sizeof(g_ram));
    g_ram[0xFFFE] = 0x00; g_ram[0xFFFF] = 0x03;
    g_ram[0xFFFA] = 0x00; g_ram[0xFFFB] = 0x04;

    g_ram[0x200] = 0x00;
    cpu = qe6502_setup(m->model);
    qe6502_set_s(&cpu, 0xFF);
    qe6502_set_flag_d(&cpu, 1);
    trace_run(&cpu, 0x200, 8, got, 0, 0);
    ok = trace_same(got, brk, 8);
    /* D is cleared by the CMOS parts only; B is set in the pushed status. */
    ok = ok && (g_ram[0x1FD] & 0x10u) != 0u &&
         (qe6502_get_flag_d(&cpu) != 0u) == !cmos;
    ok ? pass(m->name, "brk sequence", "7 cycles") :
         fail(m->name, "brk sequence", "bus %05X %05X %05X", got[2], got[3],
              got[4]);

    g_ram[0x200] = 0xEA;
    cpu = qe6502_setup(m->model);
    qe6502_set_s(&cpu, 0xFF);
    qe6502_set_flag_i(&cpu, 0);
    trace_run(&cpu, 0x200, 10, got, 1, 0);
    ok = trace_same(got, irq, 10) && (g_ram[0x1FD] & 0x10u) == 0u;
    ok ? pass(m->name, "irq sequence", "7 cycles") :
         fail(m->name, "irq sequence", "bus %05X %05X %05X", got[3], got[4],
              got[7]);

    cpu = qe6502_setup(m->model);
    qe6502_set_s(&cpu, 0xFF);
    trace_run(&cpu, 0x200, 10, got, 0, 1);
    ok = trace_same(got, nmi, 10);
    ok ? pass(m->name, "nmi sequence", "7 cycles") :
         fail(m->name, "nmi sequence", "bus %05X %05X %05X", got[3], got[4],
              got[7]);

    /* JMP ($10FF): NMOS takes the high byte from $1000, CMOS from $1100. */
    memset(g_ram, 0xEA, sizeof(g_ram));
    g_ram[0x200] = 0x6C; g_ram[0x201] = 0xFF; g_ram[0x202] = 0x10;
    g_ram[0x10FF] = 0x34; g_ram[0x1000] = 0x12; g_ram[0x1100] = 0x56;
    cpu = qe6502_setup(m->model);
    trace_run(&cpu, 0x200, 8, got, 0, 0);
    {
        unsigned want = cmos ? 0x5634u : 0x1234u;
        unsigned i, found = 0;

        for (i = 3; i < 8; i++) {
            found |= (got[i] == want);
        }
        found ? pass(m->name, "jmp (ind) page wrap", "to %04X", want) :
                fail(m->name, "jmp (ind) page wrap", "wanted %04X", want);
    }
}

static int usage(void)
{
    fprintf(stderr, "usage: cpu_suite unit IMAGES VECTORS\n"
                    "       cpu_suite full DIR [-v]\n");
    return 2;
}

int main(int argc, char **argv)
{
    int full = argc > 1 && strcmp(argv[1], "full") == 0;
    int verbose = full && argc > 3 && strcmp(argv[3], "-v") == 0;
    const char *dir;
    const char *vecdir;
    size_t i;

    if (argc < 3 || (!full && (strcmp(argv[1], "unit") != 0 || argc < 4))) {
        return usage();
    }
    dir = argv[2];
    vecdir = full ? NULL : argv[3];
    for (i = 0; i < N_MODELS; i++) {
        const cpu_model_t *m = &k_models[i];

        klaus_run(dir, m, "klaus functional", "6502_functional_test.bin",
                  0x3469u, 200000000ull);
        bus_run(m);
        if (!full && m->vectors != 0) {
            vector_run(vecdir, m);
        }
        decimal_run(dir, m);
        interrupt_run(dir, m);
        if (m->model == qe6502_model_wdc) {
            klaus_run(dir, m, "klaus 65c02 extended",
                      "65C02_extended_opcodes_test.bin", 0x24F1u,
                      200000000ull);
        } else if (m->model == qe6502_model_65c12) {
            extended_nobit_run(dir, m);
        }
    }
    for (i = 0; full && i < N_MODELS; i++) {
        harte_run(dir, &k_models[i], verbose);
    }
    printf("ran %lu checks, %lu single-step tests\n", g_checks, g_tests);
    return g_failures != 0 || g_checks == 0 || g_tests == 0;
}
