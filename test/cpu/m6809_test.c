/* Instruction tests for the 6809 core (src/cpu/mc6809nc). There is no public
 * single-step data for the 6809, so the expected results are derived from the
 * Motorola programming manual: flag rules, addressing modes, register
 * transfers, stacking and interrupts. The Tube maps the vector page FFxx
 * to FExx, so the vectors here are read from FEF2 to FEFE. */
#include <stdio.h>
#include <string.h>

#include "../../src/cpu/mc6809nc/mc6809.h"

int mc6809_left;

static uint8_t mem[0x10000];
static int failures, checks;

uint8_t copro_mc6809nc_read(uint16_t a)
{
    return mem[a];
}

void copro_mc6809nc_write(uint16_t a, uint8_t v)
{
    mem[a] = v;
}

#define CHECK(c) do { checks++; if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

enum { CODE = 0x0200, STACK = 0x0300 };

typedef struct {
    unsigned a, b, x, y, u, s, dp, cc;
} regs_t;

static void setup(const uint8_t *code, int len, const regs_t *r)
{
    memset(mem, 0, sizeof mem);
    memcpy(mem + CODE, code, (size_t)len);
    mem[0xfef8] = 0x80;     /* IRQ  vector 8000 */
    mem[0xfef6] = 0x81;     /* FIRQ vector 8100 */
    mem[0xfefa] = 0x82;     /* SWI  vector 8200 */
    mem[0xfef4] = 0x83;     /* SWI2 vector 8300 */
    mem[0xfef2] = 0x84;     /* SWI3 vector 8400 */
    mc6809nc_reset();
    set_a(r->a);
    set_b(r->b);
    set_x(r->x);
    set_y(r->y);
    set_u(r->u);
    set_s(r->s ? r->s : STACK);
    set_dp(r->dp);
    set_cc(r->cc);
    set_pc(CODE);
}

static void steps(int n)
{
    mc6809_left = n;
    mc6809nc_execute(1);
}

#define PROG(...) (const uint8_t[]){ __VA_ARGS__ }, (int)sizeof((const uint8_t[]){ __VA_ARGS__ })

static void run(const uint8_t *code, int len, const regs_t *r, int n)
{
    setup(code, len, r);
    steps(n);
}

/* Arithmetic and logic on A with an immediate operand. */
typedef struct {
    const char *name;
    uint8_t op, imm;
    unsigned a, cc, want_a, want_cc, mask;
} alu_t;

enum { N = N_FLAG, Z = Z_FLAG, V = V_FLAG, C = C_FLAG, H = H_FLAG };

static const alu_t k_alu[] = {
    { "adda half carry", 0x8b, 0x0f, 0x01, 0, 0x10, H, 0x2f },
    { "adda overflow",   0x8b, 0x80, 0x80, 0, 0x00, Z | V | C, 0x2f },
    { "adca carry in",   0x89, 0x00, 0xff, C, 0x00, H | Z | C, 0x2f },
    { "suba borrow",     0x80, 0x01, 0x00, 0, 0xff, N | C, 0x0f },
    { "suba overflow",   0x80, 0x01, 0x80, 0, 0x7f, V, 0x0f },
    { "cmpa equal",      0x81, 0x10, 0x10, 0, 0x10, Z, 0x0f },
    { "sbca borrow in",  0x82, 0x00, 0x00, C, 0xff, N | C, 0x0f },
    { "anda clears v",   0x84, 0x0f, 0xf3, V, 0x03, 0, 0x0f },
    { "ora negative",    0x8a, 0x80, 0x00, 0, 0x80, N, 0x0f },
    { "eora zero",       0x88, 0xff, 0xff, C, 0x00, Z | C, 0x0f },
    { "bita keeps a",    0x85, 0x01, 0x02, 0, 0x02, Z, 0x0f },
    { "lda negative",    0x86, 0x80, 0x00, V, 0x80, N, 0x0f },
};

static void test_alu(void)
{
    for (size_t i = 0; i < sizeof k_alu / sizeof *k_alu; i++) {
        const alu_t *t = &k_alu[i];
        regs_t r = { .a = t->a, .cc = t->cc };

        run(PROG(t->op, t->imm), &r, 1);
        if (get_a() != t->want_a || (get_cc() & t->mask) != (t->want_cc & t->mask)) {
            fprintf(stderr, "%s: a=%02x cc=%02x, want a=%02x cc=%02x\n", t->name,
                    get_a(), get_cc() & t->mask, t->want_a, t->want_cc & t->mask);
            failures++;
        }
        checks++;
    }
}

/* One-operand A instructions. */
typedef struct {
    const char *name;
    uint8_t op;
    unsigned a, cc, want_a, want_cc, mask;
} unary_t;

static const unary_t k_unary[] = {
    { "nega min",   0x40, 0x80, 0, 0x80, N | V | C, 0x0f },
    { "nega zero",  0x40, 0x00, 0, 0x00, Z, 0x0f },
    { "nega one",   0x40, 0x01, 0, 0xff, N | C, 0x0f },
    { "coma",       0x43, 0x55, 0, 0xaa, N | C, 0x0f },
    { "lsra",       0x44, 0x01, 0, 0x00, Z | C, 0x0d },
    { "rora",       0x46, 0x01, C, 0x80, N | C, 0x0d },
    { "asra",       0x47, 0x81, 0, 0xc0, N | C, 0x0d },
    { "asla n",     0x48, 0x40, 0, 0x80, N | V, 0x0f },
    { "asla c",     0x48, 0x80, 0, 0x00, Z | V | C, 0x0f },
    { "rola",       0x49, 0x80, 0, 0x00, Z | V | C, 0x0f },
    { "deca",       0x4a, 0x80, C, 0x7f, V | C, 0x0f },
    { "inca ovf",   0x4c, 0x7f, 0, 0x80, N | V, 0x0f },
    { "inca wrap",  0x4c, 0xff, 0, 0x00, Z, 0x0f },
    { "tsta",       0x4d, 0x00, V | C, 0x00, Z | C, 0x0f },
    { "clra",       0x4f, 0x55, N | V | C, 0x00, Z, 0x0f },
    { "daa carry",  0x19, 0x9a, 0, 0x00, Z | C, 0x0d },
    { "daa low",    0x19, 0x0f, 0, 0x15, 0, 0x0d },
    { "daa half",   0x19, 0x10, H, 0x16, 0, 0x0d },
    { "daa both",   0x19, 0x99, H | C, 0xff, N | C, 0x0d },
};

static void test_unary(void)
{
    for (size_t i = 0; i < sizeof k_unary / sizeof *k_unary; i++) {
        const unary_t *t = &k_unary[i];
        regs_t r = { .a = t->a, .cc = t->cc };

        run(PROG(t->op), &r, 1);
        if (get_a() != t->want_a || (get_cc() & t->mask) != (t->want_cc & t->mask)) {
            fprintf(stderr, "%s: a=%02x cc=%02x, want a=%02x cc=%02x\n", t->name,
                    get_a(), get_cc() & t->mask, t->want_a, t->want_cc & t->mask);
            failures++;
        }
        checks++;
    }
}

static void test_wide(void)
{
    regs_t r = { .a = 0xff, .b = 0xff };

    run(PROG(0xc3, 0x00, 0x01), &r, 1);                 /* ADDD #1 */
    CHECK(get_d() == 0 && (get_cc() & 0x0f) == (Z | C));
    r = (regs_t){ .a = 0x7f, .b = 0xff };
    run(PROG(0xc3, 0x00, 0x01), &r, 1);
    CHECK(get_d() == 0x8000 && (get_cc() & 0x0f) == (N | V));
    r = (regs_t){ 0 };
    run(PROG(0x83, 0x00, 0x01), &r, 1);                 /* SUBD #1 */
    CHECK(get_d() == 0xffff && (get_cc() & 0x0f) == (N | C));
    run(PROG(0xcc, 0x80, 0x00), &r, 1);                 /* LDD */
    CHECK(get_d() == 0x8000 && (get_cc() & 0x0f) == N);
    run(PROG(0x8e, 0x00, 0x00), &r, 1);                 /* LDX #0 */
    CHECK(get_x() == 0 && (get_cc() & 0x0f) == Z);
    run(PROG(0x10, 0x8e, 0x12, 0x34), &r, 1);           /* LDY */
    CHECK(get_y() == 0x1234 && get_pc() == CODE + 4);
    run(PROG(0x10, 0xce, 0x04, 0x00), &r, 1);           /* LDS */
    CHECK(get_s() == 0x0400);
    run(PROG(0xce, 0x12, 0x34), &r, 1);                 /* LDU */
    CHECK(get_u() == 0x1234);
    r = (regs_t){ .a = 0x12, .b = 0x34 };
    run(PROG(0x10, 0x83, 0x12, 0x34), &r, 1);           /* CMPD */
    CHECK(get_d() == 0x1234 && (get_cc() & 0x0f) == Z);
    r = (regs_t){ .x = 0x1000 };
    run(PROG(0x8c, 0x10, 0x01), &r, 1);                 /* CMPX */
    CHECK((get_cc() & 0x0f) == (N | C));
    r = (regs_t){ .y = 0x8000 };
    run(PROG(0x10, 0x8c, 0x00, 0x01), &r, 1);           /* CMPY */
    CHECK((get_cc() & 0x0f) == V);
    r = (regs_t){ .u = 0xffff };
    run(PROG(0x11, 0x83, 0xff, 0xff), &r, 1);           /* CMPU */
    CHECK((get_cc() & 0x0f) == Z);
    r = (regs_t){ .s = 0x0400 };
    run(PROG(0x11, 0x8c, 0x04, 0x00), &r, 1);           /* CMPS */
    CHECK((get_cc() & 0x0f) == Z);
}

static void test_misc(void)
{
    regs_t r = { .a = 0x0c, .b = 0x64 };

    run(PROG(0x3d), &r, 1);                             /* MUL */
    CHECK(get_d() == 0x04b0 && (get_cc() & (Z | C)) == C);
    r = (regs_t){ .a = 0, .b = 5 };
    run(PROG(0x3d), &r, 1);
    CHECK(get_d() == 0 && (get_cc() & (Z | C)) == Z);
    r = (regs_t){ .b = 0x80 };
    run(PROG(0x1d), &r, 1);                             /* SEX */
    CHECK(get_a() == 0xff && (get_cc() & (N | Z)) == N);
    r = (regs_t){ .b = 0 };
    run(PROG(0x1d), &r, 1);
    CHECK(get_a() == 0 && (get_cc() & (N | Z)) == Z);
    r = (regs_t){ .x = 0x00ff, .b = 0xff, .cc = 0x0f };
    run(PROG(0x3a), &r, 1);                             /* ABX */
    CHECK(get_x() == 0x01fe && (get_cc() & 0x0f) == 0x0f);
    r = (regs_t){ .cc = 0xff };
    run(PROG(0x1c, 0xaf), &r, 1);                       /* ANDCC */
    CHECK(get_cc() == 0xaf);
    r = (regs_t){ 0 };
    run(PROG(0x1a, 0x50), &r, 1);                       /* ORCC */
    CHECK(get_cc() == 0x50);
    r = (regs_t){ .a = 0x55, .dp = 0x10 };
    run(PROG(0x97, 0x20), &r, 1);                       /* STA <$20 */
    CHECK(mem[0x1020] == 0x55);
    run(PROG(0xb7, 0x12, 0x34), &r, 1);                 /* STA >$1234 */
    CHECK(mem[0x1234] == 0x55);
    r = (regs_t){ .a = 0x12, .b = 0x34 };
    run(PROG(0xfd, 0x10, 0x00), &r, 1);                 /* STD */
    CHECK(mem[0x1000] == 0x12 && mem[0x1001] == 0x34);
}

static unsigned reg_value(int id)
{
    switch (id) {
    case 0: return get_d();
    case 1: return get_x();
    case 2: return get_y();
    case 3: return get_u();
    case 4: return get_s();
    case 8: return get_a();
    case 9: return get_b();
    case 10: return get_cc();
    default: return get_dp();
    }
}

static void test_transfer(void)
{
    regs_t r = { .a = 0x12, .b = 0x34, .x = 0x1111, .y = 0x2222 };

    run(PROG(0x1f, 0x89), &r, 1);                       /* TFR A,B */
    CHECK(get_b() == 0x12 && get_a() == 0x12);
    run(PROG(0x1f, 0x12), &r, 1);                       /* TFR X,Y */
    CHECK(get_y() == 0x1111 && get_x() == 0x1111);
    run(PROG(0x1e, 0x12), &r, 1);                       /* EXG X,Y */
    CHECK(get_x() == 0x2222 && get_y() == 0x1111);
    run(PROG(0x1e, 0x89), &r, 1);                       /* EXG A,B */
    CHECK(get_a() == 0x34 && get_b() == 0x12);
    run(PROG(0x1f, 0x01), &r, 1);                       /* TFR D,X */
    CHECK(get_x() == 0x1234);
    run(PROG(0x1f, 0x8b), &r, 1);                       /* TFR A,DP */
    CHECK(reg_value(11) == 0x12);
    run(PROG(0x1f, 0x03), &r, 1);                       /* TFR D,U */
    CHECK(get_u() == 0x1234);
    run(PROG(0x1f, 0x40), &r, 1);                       /* TFR S,D */
    CHECK(get_d() == STACK);
}

/* Indexed addressing: LDA with each postbyte, X at 1000 unless noted. */
typedef struct {
    const char *name;
    uint8_t code[4];
    int len;
    unsigned a, b;
    unsigned want_ea, want_x;
} idx_t;

static const idx_t k_idx[] = {
    { ",X+",       { 0xa6, 0x80 }, 2, 0, 0, 0x1000, 0x1001 },
    { ",X++",      { 0xa6, 0x81 }, 2, 0, 0, 0x1000, 0x1002 },
    { ",-X",       { 0xa6, 0x82 }, 2, 0, 0, 0x0fff, 0x0fff },
    { ",--X",      { 0xa6, 0x83 }, 2, 0, 0, 0x0ffe, 0x0ffe },
    { ",X",        { 0xa6, 0x84 }, 2, 0, 0, 0x1000, 0x1000 },
    { "B,X neg",   { 0xa6, 0x85 }, 2, 0, 0xff, 0x0fff, 0x1000 },
    { "A,X",       { 0xa6, 0x86 }, 2, 2, 0, 0x1002, 0x1000 },
    { "5-bit +",   { 0xa6, 0x05 }, 2, 0, 0, 0x1005, 0x1000 },
    { "5-bit -",   { 0xa6, 0x1f }, 2, 0, 0, 0x0fff, 0x1000 },
    { "8-bit",     { 0xa6, 0x88, 0xfe }, 3, 0, 0, 0x0ffe, 0x1000 },
    { "16-bit",    { 0xa6, 0x89, 0x00, 0x10 }, 4, 0, 0, 0x1010, 0x1000 },
    { "D,X",       { 0xa6, 0x8b }, 2, 0x01, 0x02, 0x1102, 0x1000 },
    { "PC8",       { 0xa6, 0x8c, 0x05 }, 3, 0, 0, CODE + 3 + 5, 0x1000 },
    { "PC16",      { 0xa6, 0x8d, 0x01, 0x00 }, 4, 0, 0, CODE + 4 + 0x100, 0x1000 },
};

static void test_indexed(void)
{
    for (size_t i = 0; i < sizeof k_idx / sizeof *k_idx; i++) {
        const idx_t *t = &k_idx[i];
        regs_t r = { .a = t->a, .b = t->b, .x = 0x1000 };

        setup(t->code, t->len, &r);
        if (t->want_x == 0x0fff && t->code[1] == 0x82) {
            set_x(0x1000);
        }
        mem[t->want_ea] = 0x77;
        steps(1);
        if (get_a() != 0x77 || get_x() != t->want_x || get_pc() != CODE + (unsigned)t->len) {
            fprintf(stderr, "indexed %s: a=%02x x=%04x pc=%04x, want a=77 x=%04x\n",
                    t->name, get_a(), get_x(), get_pc(), t->want_x);
            failures++;
        }
        checks++;
    }
    /* Indirect forms read the pointer first. */
    {
        regs_t r = { .x = 0x1000 };

        setup(PROG(0xa6, 0x94), &r);                    /* LDA [,X] */
        mem[0x1000] = 0x20;
        mem[0x1001] = 0x00;
        mem[0x2000] = 0x5a;
        steps(1);
        CHECK(get_a() == 0x5a && get_x() == 0x1000);
        setup(PROG(0xa6, 0x91), &r);                    /* LDA [,X++] */
        mem[0x1000] = 0x20;
        mem[0x2000] = 0x5b;
        steps(1);
        CHECK(get_a() == 0x5b && get_x() == 0x1002);
        setup(PROG(0xa6, 0x9f, 0x30, 0x00), &r);        /* LDA [$3000] */
        mem[0x3000] = 0x20;
        mem[0x2000] = 0x5c;
        steps(1);
        CHECK(get_a() == 0x5c);
        setup(PROG(0xa6, 0x98, 0x04), &r);              /* LDA [4,X] */
        mem[0x1004] = 0x20;
        mem[0x2000] = 0x5d;
        steps(1);
        CHECK(get_a() == 0x5d);
    }
}

static void test_lea(void)
{
    regs_t r = { .x = 0x1000 };

    run(PROG(0x30, 0x05), &r, 1);                       /* LEAX 5,X */
    CHECK(get_x() == 0x1005 && !(get_cc() & Z));
    r = (regs_t){ 0 };
    run(PROG(0x30, 0x00), &r, 1);                       /* LEAX 0,X */
    CHECK(get_x() == 0 && (get_cc() & Z));
    run(PROG(0x30, 0x1f), &r, 1);                       /* LEAX -1,X */
    CHECK(get_x() == 0xffff && !(get_cc() & Z));
    r = (regs_t){ .y = 0x10 };
    run(PROG(0x31, 0x21), &r, 1);                       /* LEAY 1,Y */
    CHECK(get_y() == 0x11);
    r = (regs_t){ .s = 0x0400, .cc = 0 };
    run(PROG(0x32, 0x61), &r, 1);                       /* LEAS 1,S leaves Z */
    CHECK(get_s() == 0x0401 && !(get_cc() & Z));
    r = (regs_t){ .u = 0x0400 };
    run(PROG(0x33, 0x41), &r, 1);                       /* LEAU 1,U */
    CHECK(get_u() == 0x0401);
}

static void test_stack(void)
{
    regs_t r = { .a = 0x11, .b = 0x22, .x = 0x3344, .y = 0x5566, .u = 0x7788,
                 .dp = 0x99, .cc = 0x05 };

    run(PROG(0x34, 0x16), &r, 1);                       /* PSHS A,B,X */
    CHECK(get_s() == STACK - 4 && mem[STACK - 4] == 0x11 && mem[STACK - 3] == 0x22 &&
          mem[STACK - 2] == 0x33 && mem[STACK - 1] == 0x44);
    set_a(0);
    set_b(0);
    set_x(0);
    mem[CODE + 2] = 0x35;
    mem[CODE + 3] = 0x16;
    steps(1);                                           /* PULS A,B,X */
    CHECK(get_a() == 0x11 && get_b() == 0x22 && get_x() == 0x3344 && get_s() == STACK);

    run(PROG(0x34, 0xff), &r, 1);                       /* PSHS all */
    CHECK(get_s() == STACK - 12);
    CHECK(mem[STACK - 1] == (CODE + 2) % 256 && mem[STACK - 2] == (CODE + 2) / 256);
    CHECK(mem[STACK - 3] == 0x88 && mem[STACK - 4] == 0x77);        /* U */
    CHECK(mem[STACK - 9] == 0x99 && mem[STACK - 10] == 0x22 &&
          mem[STACK - 11] == 0x11 && mem[STACK - 12] == 0x05);

    run(PROG(0x36, 0x06), &r, 1);                       /* PSHU A,B */
    CHECK(get_u() == 0x7788 - 2 && mem[0x7788 - 2] == 0x11 && mem[0x7788 - 1] == 0x22);
    r.s = 0x0400;
    mem[0x0400] = 0x12;
    mem[0x0401] = 0x34;
    mem[CODE] = 0x35;
    mem[CODE + 1] = 0x80;                               /* PULS PC */
    set_pc(CODE);
    set_s(0x0400);
    steps(1);
    CHECK(get_pc() == 0x1234 && get_s() == 0x0402);
}

static int taken(int op, unsigned cc)
{
    int c = !!(cc & C), z = !!(cc & Z), n = !!(cc & N), v = !!(cc & V);

    switch (op) {
    case 0x20: return 1;
    case 0x21: return 0;
    case 0x22: return !(c | z);
    case 0x23: return c | z;
    case 0x24: return !c;
    case 0x25: return c;
    case 0x26: return !z;
    case 0x27: return z;
    case 0x28: return !v;
    case 0x29: return v;
    case 0x2a: return !n;
    case 0x2b: return n;
    case 0x2c: return n == v;
    case 0x2d: return n != v;
    case 0x2e: return !z && n == v;
    default: return z || n != v;
    }
}

static void test_branches(void)
{
    for (int op = 0x20; op <= 0x2f; op++) {
        for (unsigned cc = 0; cc < 16; cc++) {
            regs_t r = { .cc = cc };
            unsigned want = CODE + (taken(op, cc) ? 2 + 4 : 2);

            run(PROG((uint8_t)op, 0x04), &r, 1);
            if (get_pc() != want) {
                fprintf(stderr, "branch %02x cc=%x: pc=%04x want %04x\n", op, cc, get_pc(), want);
                failures++;
            }
            want = CODE + (taken(op, cc) ? 4 + 0x10 : 4);
            run(PROG(0x10, (uint8_t)op, 0x00, 0x10), &r, 1);
            if (op != 0x20 && get_pc() != want) {
                fprintf(stderr, "long branch %02x cc=%x: pc=%04x want %04x\n", op, cc, get_pc(), want);
                failures++;
            }
            checks += 2;
        }
    }
    {
        regs_t r = { 0 };

        run(PROG(0x16, 0x00, 0x10), &r, 1);             /* LBRA */
        CHECK(get_pc() == CODE + 3 + 0x10);
        run(PROG(0x7e, 0x12, 0x34), &r, 1);             /* JMP */
        CHECK(get_pc() == 0x1234);
    }
}

static void test_calls(void)
{
    regs_t r = { 0 };

    run(PROG(0x8d, 0x04), &r, 1);                       /* BSR */
    CHECK(get_pc() == CODE + 6 && get_s() == STACK - 2);
    CHECK(mem[STACK - 2] == 0x02 && mem[STACK - 1] == 0x02);
    mem[get_pc()] = 0x39;                               /* RTS */
    steps(1);
    CHECK(get_pc() == CODE + 2 && get_s() == STACK);
    run(PROG(0xbd, 0x12, 0x34), &r, 1);                 /* JSR */
    CHECK(get_pc() == 0x1234 && mem[STACK - 2] == 0x02 && mem[STACK - 1] == 0x03);
    run(PROG(0x17, 0x00, 0x10), &r, 1);                 /* LBSR */
    CHECK(get_pc() == CODE + 3 + 0x10 && mem[STACK - 1] == 0x03);
    r.x = 0x1000;
    run(PROG(0xad, 0x84), &r, 1);                       /* JSR ,X */
    CHECK(get_pc() == 0x1000 && mem[STACK - 1] == 0x02);
}

static void test_interrupts(void)
{
    regs_t r = { .a = 1, .b = 2, .x = 0x0304, .y = 0x0506, .u = 0x0708, .dp = 9, .cc = 0 };

    run(PROG(0x3f), &r, 1);                             /* SWI */
    CHECK(get_pc() == 0x8200 && get_s() == STACK - 12);
    CHECK((get_cc() & (E_FLAG | F_FLAG | I_FLAG)) == (E_FLAG | F_FLAG | I_FLAG));
    CHECK(mem[STACK - 12] == (E_FLAG) && mem[STACK - 11] == 1 && mem[STACK - 10] == 2);
    CHECK(mem[STACK - 1] == 0x01 && mem[STACK - 2] == 0x02);
    mem[0x8200] = 0x3b;                                 /* RTI */
    steps(1);
    CHECK(get_pc() == CODE + 1 && get_s() == STACK && get_a() == 1 && get_b() == 2 &&
          get_x() == 0x0304 && get_y() == 0x0506 && get_u() == 0x0708 && get_dp() == 9 &&
          get_cc() == E_FLAG);

    run(PROG(0x10, 0x3f), &r, 1);                       /* SWI2 leaves I and F */
    CHECK(get_pc() == 0x8300 && !(get_cc() & (F_FLAG | I_FLAG)) && (get_cc() & E_FLAG));
    run(PROG(0x11, 0x3f), &r, 1);                       /* SWI3 */
    CHECK(get_pc() == 0x8400 && !(get_cc() & (F_FLAG | I_FLAG)));

    r.cc = 0;
    setup(PROG(0x12), &r);                              /* IRQ taken */
    mc6809nc_request_irq(0);
    CHECK(get_pc() == 0x8000 && get_s() == STACK - 12 && (get_cc() & (E_FLAG | I_FLAG)) == (E_FLAG | I_FLAG));
    CHECK(!(get_cc() & F_FLAG));
    r.cc = I_FLAG;
    setup(PROG(0x12), &r);                              /* IRQ masked */
    mc6809nc_request_irq(0);
    CHECK(get_pc() == CODE && get_s() == STACK);
    r.cc = 0;
    setup(PROG(0x12), &r);                              /* FIRQ stacks CC and PC only */
    mc6809nc_request_firq(0);
    CHECK(get_pc() == 0x8100 && get_s() == STACK - 3 && (get_cc() & (E_FLAG | F_FLAG | I_FLAG)) == (F_FLAG | I_FLAG));
    CHECK(mem[STACK - 3] == 0 && mem[STACK - 1] == 0x00 && mem[STACK - 2] == 0x02);
    mem[0x8100] = 0x3b;                                 /* RTI pops three bytes */
    steps(1);
    CHECK(get_pc() == CODE && get_s() == STACK && get_cc() == 0);
}

int main(void)
{
    test_alu();
    test_unary();
    test_wide();
    test_misc();
    test_transfer();
    test_indexed();
    test_lea();
    test_stack();
    test_branches();
    test_calls();
    test_interrupts();
    printf("m6809: %d checks, %d failed\n", checks, failures);
    return failures || checks == 0;
}
