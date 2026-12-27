/* Single-step tests for the Z80 core (src/cpu/yaze/simz80.c) against the
 * SingleStepTests Z80 vectors, converted by tools/cpu/mkz80.py.
 *
 *   z80_suite unit FILE       the vendored vector file
 *   z80_suite full DIR [-v]   every converted file in DIR; each must hold
 *                             1000 tests and there must be 1604 files
 *
 * Registers, the undocumented X and Y flags, MEMPTR, memory and port traffic
 * are compared after one instruction. Bus cycles are not. A run that
 * executes no tests, or fewer than expected, fails. */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/cpu/yaze/simz80.h"

int yaze_left;

enum { UNIT_MIN_TESTS = 3208, FULL_FILES = 1604, FULL_PER_FILE = 1000 };

static uint8_t mem[0x10000];
static uint8_t dirty[0x10000];
static struct {
    unsigned addr;
    unsigned value;
    int write;
} ports[8];
static int nports;
static int port_reads, port_writes;
static unsigned wr_addr[8], wr_val[8];
static int wr_count;

unsigned char copro_z80_read_mem(unsigned int a)
{
    return mem[a & 0xffff];
}

void copro_z80_write_mem(unsigned int a, unsigned char v)
{
    a &= 0xffff;
    mem[a] = v;
    dirty[a] = 1;
}

unsigned char copro_z80_read_io(unsigned int a)
{
    for (int i = 0; i < nports; i++) {
        if (!ports[i].write && ports[i].addr == (a & 0xffff)) {
            port_reads++;
            return (unsigned char)ports[i].value;
        }
    }
    port_reads += 1000;
    return 0xff;
}

void copro_z80_write_io(unsigned int a, unsigned char v)
{
    if (wr_count < 8) {
        wr_addr[wr_count] = a & 0xffff;
        wr_val[wr_count] = v;
        wr_count++;
    }
    port_writes++;
}

typedef struct {
    simz80_state_t st;
    int nram;
    struct { unsigned addr, value; } ram[512];
} tstate_t;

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

static int parse_state(const char **p, tstate_t *t)
{
    simz80_state_t *s = &t->st;
    unsigned a, f;
    unsigned long v[25];

    for (int i = 0; i < 25; i++) {
        v[i] = num(p);
    }
    memset(s, 0, sizeof *s);
    s->pc = (uint16_t)v[0];
    s->sp = (uint16_t)v[1];
    a = (unsigned)v[2];
    f = (unsigned)v[7];
    s->af = (uint16_t)(a << 8 | f);
    s->bc = (uint16_t)(v[3] << 8 | v[4]);
    s->de = (uint16_t)(v[5] << 8 | v[6]);
    s->hl = (uint16_t)(v[8] << 8 | v[9]);
    s->i = (uint8_t)v[10];
    s->r = (uint8_t)v[11];
    s->wz = (uint16_t)v[12];
    s->ix = (uint16_t)v[13];
    s->iy = (uint16_t)v[14];
    s->af2 = (uint16_t)v[15];
    s->bc2 = (uint16_t)v[16];
    s->de2 = (uint16_t)v[17];
    s->hl2 = (uint16_t)v[18];
    s->im = (uint8_t)v[19];
    s->p = (uint8_t)v[20];
    s->q = (uint8_t)v[21];
    s->iff1 = (uint8_t)v[22];
    s->iff2 = (uint8_t)v[23];
    s->ei = (uint8_t)v[24];
    skip(p);
    if (*(*p)++ != ';') {
        return -1;
    }
    t->nram = 0;
    for (skip(p); **p && **p != ';'; skip(p)) {
        if (t->nram >= 512) {
            return -1;
        }
        t->ram[t->nram].addr = (unsigned)num(p);
        (*p)++;
        t->ram[t->nram].value = (unsigned)num(p);
        t->nram++;
    }
    return 0;
}

static const char *const k_names[] = {
    "pc", "sp", "af", "bc", "de", "hl", "af'", "bc'", "de'", "hl'", "ix", "iy",
    "wz", "i", "r", "iff1", "iff2", "im", "q", "p", "ei"
};

static void fields(const simz80_state_t *s, unsigned *o)
{
    unsigned v[] = {
        s->pc, s->sp, s->af, s->bc, s->de, s->hl, s->af2, s->bc2, s->de2,
        s->hl2, s->ix, s->iy, s->wz, s->i, s->r, s->iff1, s->iff2, s->im,
        s->q, s->p, s->ei
    };
    memcpy(o, v, sizeof v);
}

enum { NFIELDS = 21 };

static long g_tests, g_fail;
static int g_verbose;

/* Run one line; returns 0 on a pass, else prints (verbose) and returns 1. */
static int run_line(const char *line, unsigned *bad, int *nbad)
{
    const char *p = line;
    tstate_t in, out;
    unsigned want[NFIELDS], got[NFIELDS];
    simz80_state_t after;
    char name[64];
    int n = 0;

    while (*p && *p != ' ' && n < 63) {
        name[n++] = *p++;
    }
    name[n] = 0;
    num(&p);
    skip(&p);
    p++;
    if (parse_state(&p, &in) || (p++, parse_state(&p, &out))) {
        fprintf(stderr, "bad vector: %s\n", name);
        exit(2);
    }
    nports = 0;
    p++;
    for (skip(&p); *p && *p != '\n'; skip(&p)) {
        ports[nports].addr = (unsigned)num(&p);
        p++;
        ports[nports].value = (unsigned)num(&p);
        p++;
        ports[nports].write = *p++ == 'w';
        nports++;
    }
    memset(dirty, 0, sizeof dirty);
    for (int i = 0; i < in.nram; i++) {
        mem[in.ram[i].addr] = (uint8_t)in.ram[i].value;
    }
    port_reads = port_writes = wr_count = 0;
    simz80_reset();
    simz80_set_state(&in.st);
    yaze_left = 1;
    simz80_execute(1);
    simz80_get_state(&after);
    *nbad = 0;
    fields(&out.st, want);
    fields(&after, got);
    for (int i = 0; i < NFIELDS; i++) {
        if (want[i] != got[i]) {
            bad[(*nbad)++] = (unsigned)i;
            if (g_verbose > 1) {
                printf("  %s %s want %x got %x\n", name, k_names[i], want[i],
                       got[i]);
            }
        }
    }
    for (int i = 0; i < out.nram; i++) {
        if (mem[out.ram[i].addr] != out.ram[i].value) {
            bad[(*nbad)++] = 100;
            break;
        }
    }
    for (int a = 0; a < 0x10000; a++) {
        if (dirty[a]) {
            int found = 0;

            for (int i = 0; i < out.nram; i++) {
                found |= out.ram[i].addr == (unsigned)a;
            }
            if (!found) {
                bad[(*nbad)++] = 101;
                break;
            }
        }
    }
    {
        int nw = 0, nr = 0;

        for (int i = 0; i < nports; i++) {
            nw += ports[i].write;
            nr += !ports[i].write;
        }
        if (nw != port_writes || nr != port_reads) {
            bad[(*nbad)++] = 102;
        } else {
            int w = 0;

            for (int i = 0; i < nports; i++) {
                if (ports[i].write) {
                    if (ports[i].addr != wr_addr[w] ||
                        ports[i].value != wr_val[w]) {
                        bad[(*nbad)++] = 103;
                    }
                    w++;
                }
            }
        }
    }
    return *nbad != 0;
}

/* Tally per opcode file: the failing field names and first example. */
static int run_file(const char *path, int expect_exact, int *count_out)
{
    FILE *f = fopen(path, "r");
    static char line[8192];
    char cur[64] = "";
    long ncur = 0, nfail = 0;
    unsigned seen[128] = {0};
    char first[64] = "";
    int total = 0;

    if (!f) {
        return -1;
    }
    for (;;) {
        int isend = fgets(line, sizeof line, f) == NULL;
        char name[64] = "";

        if (!isend && line[0] == '#') {
            continue;
        }
        if (!isend) {
            sscanf(line, "%63s", name);
        }
        if (isend || strcmp(name, cur)) {
            if (cur[0] && g_verbose && nfail) {
                printf("%-14s %ld/%ld fail:", cur, nfail, ncur);
                for (unsigned i = 0; i < 128; i++) {
                    if (seen[i]) {
                        if (i < NFIELDS) {
                            printf(" %s=%u", k_names[i], seen[i]);
                        } else {
                            printf(" #%u=%u", i, seen[i]);
                        }
                    }
                }
                printf("  (%s)\n", first);
            }
            if (isend) {
                break;
            }
            strcpy(cur, name);
            ncur = nfail = 0;
            memset(seen, 0, sizeof seen);
            first[0] = 0;
        }
        {
            unsigned bad[256];
            int nbad;

            ncur++;
            total++;
            g_tests++;
            if (run_line(line, bad, &nbad)) {
                nfail++;
                g_fail++;
                if (!first[0]) {
                    char idx[16];

                    sscanf(line, "%*s %15s", idx);
                    snprintf(first, sizeof first, "test %s", idx);
                }
                for (int i = 0; i < nbad; i++) {
                    seen[bad[i] < 128 ? bad[i] : 127]++;
                }
            }
        }
    }
    fclose(f);
    (void)expect_exact;
    *count_out = total;
    return 0;
}

static int g_checks_failed;

static void check(int ok, const char *what)
{
    if (!ok) {
        printf("fail: %s\n", what);
        g_checks_failed++;
    }
}

static void run_n(int n)
{
    yaze_left = n;
    simz80_execute(n);
}

/* Behaviour a single-step vector cannot show: instruction boundaries
 * inside a block instruction, HALT, and interrupt acceptance. */
static void behaviour_tests(void)
{
    simz80_state_t st;

    memset(mem, 0, sizeof mem);
    simz80_reset();
    simz80_get_state(&st);
    st.pc = 0x1000;
    st.sp = 0x8000;
    st.bc = 3;
    st.hl = 0x2000;
    st.de = 0x3000;
    mem[0x1000] = 0xed;
    mem[0x1001] = 0xb0;
    mem[0x2000] = 0x11;
    mem[0x2001] = 0x22;
    mem[0x2002] = 0x33;
    simz80_set_state(&st);
    run_n(1);
    simz80_get_state(&st);
    check(st.pc == 0x1000 && st.bc == 2 && mem[0x3000] == 0x11,
          "LDIR stops after one iteration with PC on the instruction");
    run_n(2);
    simz80_get_state(&st);
    check(st.pc == 0x1002 && st.bc == 0 && mem[0x3002] == 0x33,
          "LDIR completes after the last iteration");

    simz80_reset();
    simz80_get_state(&st);
    st.pc = 0x1000;
    st.sp = 0x8000;
    mem[0x1000] = 0xfb;   /* EI */
    mem[0x1001] = 0x76;   /* HALT */
    mem[0x1002] = 0x00;
    simz80_set_state(&st);
    run_n(1);
    check(!simz80_is_IRQ_enabled(), "no interrupt is taken straight after EI");
    run_n(1);
    simz80_get_state(&st);
    check(st.pc == 0x1002 && simz80_is_IRQ_enabled(), "HALT leaves PC after it");
    run_n(50);
    simz80_get_state(&st);
    check(st.pc == 0x1002, "HALT holds until an interrupt");
    mem[0xfffe] = 0x00;
    mem[0xffff] = 0x40;
    simz80_IRQ();
    run_n(1);
    simz80_get_state(&st);
    check(st.pc == 0x4001 && st.sp == 0x7ffe && mem[0x7ffe] == 0x02 &&
          mem[0x7fff] == 0x10 && !st.iff1 && !st.iff2,
          "an interrupt ends HALT and pushes the address after it");

    simz80_reset();
    simz80_get_state(&st);
    st.pc = 0x1000;
    st.sp = 0x8000;
    st.iff1 = st.iff2 = 1;
    simz80_set_state(&st);
    simz80_NMI();
    simz80_get_state(&st);
    check(st.pc == 0x66 && !st.iff1 && st.iff2, "NMI clears IFF1 only");
    mem[0x66] = 0xed;
    mem[0x67] = 0x45;   /* RETN */
    run_n(1);
    simz80_get_state(&st);
    check(st.pc == 0x1000 && st.iff1, "RETN restores IFF1 from IFF2");
}

static int cmp_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

int main(int argc, char **argv)
{
    int nfiles = 0, rc = 0;

    if (argc < 3) {
        fprintf(stderr, "usage: z80_suite unit FILE | full DIR [-v]\n");
        return 2;
    }
    g_verbose = argc > 3 ? (argc > 4 ? 2 : 1) : 0;
    if (!strcmp(argv[1], "unit")) {
        int n;

        g_verbose = 1;
        if (run_file(argv[2], 0, &n)) {
            printf("fail: cannot read %s\n", argv[2]);
            return 1;
        }
        nfiles = 1;
        if (g_tests < UNIT_MIN_TESTS) {
            printf("fail: %ld tests in %s, expected at least %d\n", g_tests,
                   argv[2], UNIT_MIN_TESTS);
            rc = 1;
        }
    } else {
        DIR *d = opendir(argv[2]);
        struct dirent *e;
        char *names[2000];
        int nn = 0;

        if (!d) {
            printf("fail: cannot open %s (run make cpu-full)\n", argv[2]);
            return 1;
        }
        while ((e = readdir(d)) != NULL) {
            size_t l = strlen(e->d_name);

            if (l > 4 && !strcmp(e->d_name + l - 4, ".vec") && nn < 2000) {
                names[nn++] = strdup(e->d_name);
            }
        }
        closedir(d);
        qsort(names, (size_t)nn, sizeof *names, cmp_name);
        for (int i = 0; i < nn; i++) {
            char path[512];
            int n = 0;

            snprintf(path, sizeof path, "%s/%s", argv[2], names[i]);
            if (run_file(path, 1, &n) || n != FULL_PER_FILE) {
                printf("fail: %s holds %d tests, expected %d\n", names[i], n,
                       FULL_PER_FILE);
                rc = 1;
            }
            free(names[i]);
            nfiles++;
        }
        if (nfiles != FULL_FILES) {
            printf("fail: %d files in %s, expected %d\n", nfiles, argv[2],
                   FULL_FILES);
            rc = 1;
        }
    }
    behaviour_tests();
    printf("z80: ran %ld tests in %d files, %ld failed, %d checks failed\n",
           g_tests, nfiles, g_fail, g_checks_failed);
    return rc || g_fail || g_tests == 0 || g_checks_failed;
}
