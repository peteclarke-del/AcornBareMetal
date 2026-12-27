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

int main(void)
{
    test_alu();
    test_unary();
    test_wide();
    test_misc();
    test_transfer();
    printf("m6809: %d checks, %d failed\n", checks, failures);
    return failures || checks == 0;
}
