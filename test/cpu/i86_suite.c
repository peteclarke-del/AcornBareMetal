/* Single-step tests for the 80186 core (src/cpu/cpu80186) against the
 * SingleStepTests 8088 vectors, converted by tools/cpu/mk8088.py. The
 * instructions the 8088 and 80186 share are checked; tools/cpu/mk8088.py
 * lists what is left out.
 *
 *   i86_suite unit FILE       the vendored vector file
 *   i86_suite full DIR [-v]   every converted file in DIR
 *
 * Registers, the flags the 8088 defines, and memory are compared after one
 * instruction. Bus cycles are not. A run that executes no tests, or fewer
 * than expected, fails. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/cpu/cpu80186/cpu80186_host.h"
#include "../../src/cpu/cpu80186/cpu80186.c"

int cpu80186_left;

static uint8_t mem[0x100000];
static uint8_t before[0x100000];
static uint32_t touched[4096];
static int ntouched;

void write86(uint32_t a, uint8_t v)
{
    a &= 0xfffff;
    if (ntouched < 4096) {
        touched[ntouched++] = a;
    }
    mem[a] = v;
}

void writew86(uint32_t a, uint16_t v)
{
    write86(a, (uint8_t)v);
    write86(a + 1, (uint8_t)(v >> 8));
}

uint8_t read86(uint32_t a)
{
    return mem[a & 0xfffff];
}

uint16_t readw86(uint32_t a)
{
    return (uint16_t)(read86(a) | read86(a + 1) << 8);
}

void portout(uint16_t p, uint8_t v) { (void)p; (void)v; }
void portout16(uint16_t p, uint16_t v) { (void)p; (void)v; }
uint8_t portin(uint16_t p) { (void)p; return 0xff; }
uint16_t portin16(uint16_t p) { (void)p; return 0xffff; }

enum { UNIT_MIN_TESTS = 2000 };
enum { NREG = 14, MAXBYTES = 16, MAXRAM = 512 };

static const char *const k_names[NREG] = {
    "ax", "bx", "cx", "dx", "cs", "ss", "ds", "es", "sp", "bp", "si", "di",
    "ip", "flags"
};

static unsigned long num(const char **p)
{
    char *e;
    unsigned long v = strtoul(*p, &e, 16);

    *p = e;
    return v;
}

static void skip(const char **p)
{
    while (**p == ' ') {
        (*p)++;
    }
}

static int sep(const char **p)
{
    skip(p);
    if (**p != ';') {
        return -1;
    }
    (*p)++;
    return 0;
}

typedef struct {
    unsigned r[NREG];
    int n;
    struct { uint32_t a; uint8_t v; } ram[MAXRAM];
} state_t;

static int parse_regs(const char **p, state_t *s)
{
    for (int i = 0; i < NREG; i++) {
        s->r[i] = (unsigned)num(p);
    }
    return sep(p);
}

static int parse_ram(const char **p, state_t *s)
{
    s->n = 0;
    for (skip(p); **p && **p != ';'; skip(p)) {
        if (s->n >= MAXRAM) {
            return -1;
        }
        s->ram[s->n].a = (uint32_t)num(p);
        (*p)++;
        s->ram[s->n].v = (uint8_t)num(p);
        s->n++;
    }
    return 0;
}

static void load(const state_t *s)
{
    regs.wordregs[regax] = (uint16_t)s->r[0];
    regs.wordregs[regbx] = (uint16_t)s->r[1];
    regs.wordregs[regcx] = (uint16_t)s->r[2];
    regs.wordregs[regdx] = (uint16_t)s->r[3];
    segregs[regcs] = (uint16_t)s->r[4];
    segregs[regss] = (uint16_t)s->r[5];
    segregs[regds] = (uint16_t)s->r[6];
    segregs[reges] = (uint16_t)s->r[7];
    regs.wordregs[regsp] = (uint16_t)s->r[8];
    regs.wordregs[regbp] = (uint16_t)s->r[9];
    regs.wordregs[regsi] = (uint16_t)s->r[10];
    regs.wordregs[regdi] = (uint16_t)s->r[11];
    ip = (uint16_t)s->r[12];
    decodeflagsword((uint16_t)s->r[13]);
}

static void save(unsigned *o)
{
    o[0] = regs.wordregs[regax];
    o[1] = regs.wordregs[regbx];
    o[2] = regs.wordregs[regcx];
    o[3] = regs.wordregs[regdx];
    o[4] = segregs[regcs];
    o[5] = segregs[regss];
    o[6] = segregs[regds];
    o[7] = segregs[reges];
    o[8] = regs.wordregs[regsp];
    o[9] = regs.wordregs[regbp];
    o[10] = regs.wordregs[regsi];
    o[11] = regs.wordregs[regdi];
    o[12] = ip;
    o[13] = makeflagsword() | 0xf000;
}

static long g_tests, g_fail;
static int g_verbose;
static long g_file_fail;

static int is_rep(const uint8_t *b, int n)
{
    for (int i = 0; i < n && i < 4; i++) {
        if (b[i] == 0xf2 || b[i] == 0xf3) {
            return 1;
        }
        if (b[i] != 0x26 && b[i] != 0x2e && b[i] != 0x36 && b[i] != 0x3e) {
            return 0;
        }
    }
    return 0;
}

static int run_line(const char *line)
{
    const char *p = line;
    state_t in, out;
    uint8_t bytes[MAXBYTES];
    unsigned mask, got[NREG];
    uint32_t skip_frame = ~0u;
    char name[32], bad[256] = "";
    int n = 0, nb = 0;

    while (*p && *p != ' ' && n < 31) {
        name[n++] = *p++;
    }
    name[n] = 0;
    num(&p);
    if (sep(&p)) {
        goto malformed;
    }
    for (skip(&p); *p && *p != ';'; skip(&p)) {
        if (nb >= MAXBYTES) {
            goto malformed;
        }
        bytes[nb++] = (uint8_t)num(&p);
    }
    if (sep(&p) || parse_regs(&p, &in) || parse_ram(&p, &in) || sep(&p) ||
        parse_regs(&p, &out) || parse_ram(&p, &out) || sep(&p)) {
        goto malformed;
    }
    mask = (unsigned)num(&p);

    for (int i = 0; i < ntouched; i++) {
        mem[touched[i]] = before[touched[i]];
    }
    ntouched = 0;
    for (int i = 0; i < in.n; i++) {
        mem[in.ram[i].a] = before[in.ram[i].a] = in.ram[i].v;
        touched[ntouched++] = in.ram[i].a;
    }
    ntouched = 0;
    load(&in);
    for (int pass = 0; pass < 1 << 18; pass++) {
        cpu80186_left = 1;
        exec86(1);
        if (!is_rep(bytes, nb) || ip != in.r[12]) {
            break;
        }
    }
    save(got);
    /* A divide fault leaves the arithmetic flags undefined, in the register
     * and in the flags word it pushes. */
    if (out.r[8] == ((in.r[8] - 6u) & 0xffff) && out.r[12] == readw86(0) &&
        (name[0] == 'F' || name[0] == 'D')) {
        mask &= 0xf700;
        skip_frame = ((out.r[5] << 4) + ((out.r[8] + 4) & 0xffff)) & 0xfffff;
    }
    got[13] = (got[13] & mask) | (out.r[13] & ~mask);
    got[13] |= 0x0002;
    out.r[13] |= 0x0002;
    for (int i = 0; i < NREG; i++) {
        if (got[i] != out.r[i]) {
            snprintf(bad + strlen(bad), sizeof bad - strlen(bad),
                     " %s=%x want %x;", k_names[i], got[i], out.r[i]);
        }
    }
    for (int i = 0; i < out.n; i++) {
        if (out.ram[i].a - skip_frame < 2) {
            continue;
        }
        if (mem[out.ram[i].a] != out.ram[i].v) {
            snprintf(bad + strlen(bad), sizeof bad - strlen(bad),
                     " [%x]=%x want %x;", (unsigned)out.ram[i].a,
                     mem[out.ram[i].a], out.ram[i].v);
        }
    }
    for (int i = 0; i < ntouched; i++) {
        int listed = 0;

        for (int j = 0; j < out.n; j++) {
            listed |= out.ram[j].a == touched[i];
        }
        if (!listed && mem[touched[i]] != before[touched[i]]) {
            snprintf(bad + strlen(bad), sizeof bad - strlen(bad),
                     " stray write [%x];", (unsigned)touched[i]);
            break;
        }
    }
    g_tests++;
    if (bad[0]) {
        g_fail++;
        if (g_verbose && ++g_file_fail <= 3) {
            printf("FAIL %s:%s\n", name, bad);
        }
        return 1;
    }
    return 0;

malformed:
    fprintf(stderr, "bad vector: %.60s\n", line);
    exit(2);
}

static int run_file(const char *path, long *count)
{
    FILE *f = fopen(path, "r");
    char *buf = malloc(1 << 16);
    long n = 0;

    g_file_fail = 0;
    if (!f || !buf) {
        fprintf(stderr, "cannot read %s\n", path);
        return -1;
    }
    while (fgets(buf, 1 << 16, f)) {
        if (buf[0] == '#' || buf[0] == '\n') {
            continue;
        }
        run_line(buf);
        n++;
    }
    fclose(f);
    free(buf);
    *count = n;
    return 0;
}

static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

int main(int argc, char **argv)
{
    long n, files = 0;

    if (argc < 3) {
        fprintf(stderr, "usage: i86_suite unit FILE | full DIR [-v]\n");
        return 2;
    }
    g_verbose = argc > 3 && !strcmp(argv[3], "-v");
    if (!strcmp(argv[1], "unit")) {
        if (run_file(argv[2], &n)) {
            return 1;
        }
        if (n < UNIT_MIN_TESTS) {
            fprintf(stderr, "i86: %ld vectors, expected at least %d\n", n, UNIT_MIN_TESTS);
            return 1;
        }
    } else {
        DIR *d = opendir(argv[2]);
        struct dirent *e;
        char *names[512];
        int nn = 0;

        if (!d) {
            fprintf(stderr, "i86: cannot open %s\n", argv[2]);
            return 1;
        }
        while ((e = readdir(d)) && nn < 512) {
            if (strstr(e->d_name, ".vec")) {
                names[nn++] = strdup(e->d_name);
            }
        }
        closedir(d);
        qsort(names, (size_t)nn, sizeof *names, by_name);
        for (int i = 0; i < nn; i++) {
            char path[512];
            long before_fail = g_fail;

            snprintf(path, sizeof path, "%s/%s", argv[2], names[i]);
            if (run_file(path, &n)) {
                return 1;
            }
            files++;
            if (g_verbose && g_fail != before_fail) {
                printf("%s: %ld failures\n", names[i], g_fail - before_fail);
            }
            free(names[i]);
        }
        if (files < 200) {
            fprintf(stderr, "i86: %ld files, expected at least 200\n", files);
            return 1;
        }
    }
    printf("i86: ran %ld tests, %ld failed\n", g_tests, g_fail);
    return g_tests == 0 || g_fail ? 1 : 0;
}
