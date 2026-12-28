/* The 6809 ALU, load, store and read-modify-write groups through every
 * operand mode (immediate, direct, indexed, extended). Each result is
 * compared with a model of the flag rules in the Motorola programming
 * manual, so one rule is checked in all four modes. */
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

enum { CODE = 0x0200, DP = 0x12, DIRECT = 0x1234, INDEX = 0x2000, EXT = 0x3456 };
enum { NZVC = N_FLAG | Z_FLAG | V_FLAG | C_FLAG, NZVCH = NZVC | H_FLAG };

/* Operand modes: the opcode offset from the immediate form, the operand
 * bytes after the opcode, and where the operand sits. */
typedef struct {
    const char *name;
    unsigned off;
    uint8_t operand[3];
    int nbytes;
    unsigned addr; /* 0 for immediate */
} mode_t6809;

static const mode_t6809 k_modes[] = {
    {"imm", 0x00, {0}, 0, 0},
    {"dir", 0x10, {0x34}, 1, DIRECT},
    {"idx", 0x20, {0x84}, 1, INDEX},
    {"ext", 0x30, {0x34, 0x56}, 2, EXT},
};

static void start(unsigned cc)
{
    memset(mem, 0, sizeof mem);
    mc6809nc_reset();
    set_dp(DP);
    set_x(INDEX);
    set_s(0x0800);
    set_u(0x0900);
    set_cc(cc);
    set_pc(CODE);
}

static void steps(int n)
{
    mc6809_left = n;
    mc6809nc_execute(1);
}

/* Place the instruction: prefix bytes, opcode, then the operand bytes. For
 * immediate mode the operand is the value itself (one or two bytes). */
static void place(const mode_t6809 *m, const uint8_t *pre, int npre, unsigned op,
                  unsigned value, int width)
{
    uint8_t *p = mem + CODE;

    for (int i = 0; i < npre; i++) {
        *p++ = pre[i];
    }
    *p++ = (uint8_t)(op + m->off);
    if (m->addr == 0) {
        if (width == 2) {
            *p++ = (uint8_t)(value >> 8);
        }
        *p++ = (uint8_t)value;
    } else {
        for (int i = 0; i < m->nbytes; i++) {
            *p++ = m->operand[i];
        }
        mem[m->addr] = (uint8_t)(width == 2 ? value >> 8 : value);
        if (width == 2) {
            mem[m->addr + 1] = (uint8_t)value;
        }
    }
}

static unsigned model_sub(unsigned a, unsigned m, unsigned c, unsigned bits, unsigned *r)
{
    unsigned top = 1u << (bits - 1), mask = (top << 1) - 1;
    unsigned res = (a - m - c) & mask, cc = 0;

    if (res & top) cc |= N_FLAG;
    if (res == 0) cc |= Z_FLAG;
    if ((a ^ m) & (a ^ res) & top) cc |= V_FLAG;
    if (a < m + c) cc |= C_FLAG;
    *r = res;
    return cc;
}

static unsigned model_add(unsigned a, unsigned m, unsigned c, unsigned bits, unsigned *r)
{
    unsigned top = 1u << (bits - 1), mask = (top << 1) - 1;
    unsigned res = (a + m + c) & mask, cc = 0;

    if (res & top) cc |= N_FLAG;
    if (res == 0) cc |= Z_FLAG;
    if (~(a ^ m) & (a ^ res) & top) cc |= V_FLAG;
    if (a + m + c > mask) cc |= C_FLAG;
    if (bits == 8 && ((a & 15u) + (m & 15u) + c) > 15u) cc |= H_FLAG;
    *r = res;
    return cc;
}

static unsigned model_logic(unsigned v, unsigned bits)
{
    unsigned top = 1u << (bits - 1), mask = (top << 1) - 1;

    return ((v & top) ? N_FLAG : 0) | ((v & mask) == 0 ? Z_FLAG : 0);
}

/* The accumulator groups, A at 0x80 and B at 0xC0; n is the row. */
static const struct { const char *name; unsigned n; } k_rows[] = {
    {"sub", 0x0}, {"cmp", 0x1}, {"sbc", 0x2}, {"and", 0x4}, {"bit", 0x5},
    {"ld", 0x6}, {"eor", 0x8}, {"adc", 0x9}, {"or", 0xA}, {"add", 0xB},
};

static const unsigned k_vals[][2] = {
    {0x00, 0x00}, {0x01, 0xFF}, {0x7F, 0x01}, {0x80, 0x01}, {0x80, 0x80},
    {0x0F, 0x01}, {0xFF, 0xFF}, {0x55, 0xAA}, {0x12, 0x34},
};

static void test_accumulator_rows(void)
{
    for (int b = 0; b < 2; b++) {
        for (size_t row = 0; row < sizeof k_rows / sizeof *k_rows; row++) {
            for (size_t mi = 0; mi < sizeof k_modes / sizeof *k_modes; mi++) {
                for (size_t vi = 0; vi < sizeof k_vals / sizeof *k_vals; vi++) {
                    for (unsigned cin = 0; cin < 2; cin++) {
                        unsigned a = k_vals[vi][0], m = k_vals[vi][1];
                        unsigned want = a, cc = 0, keep = 0, mask = NZVC;
                        unsigned n = k_rows[row].n;
                        unsigned got, got_cc;

                        start(cin ? C_FLAG : 0);
                        place(&k_modes[mi], NULL, 0, (b ? 0xC0 : 0x80) + n, m, 1);
                        b ? set_b(a) : set_a(a);
                        switch (n) {
                        case 0x0: case 0x1: case 0x2:
                            cc = model_sub(a, m, n == 2 ? cin : 0, 8, &want);
                            if (n == 1) want = a;
                            break;
                        case 0xB: case 0x9:
                            cc = model_add(a, m, n == 9 ? cin : 0, 8, &want);
                            mask = NZVCH;
                            break;
                        case 0x4: case 0x5: want = a & m; cc = model_logic(want, 8);
                            keep = cin; if (n == 5) want = a; break;
                        case 0x8: want = a ^ m; cc = model_logic(want, 8); keep = cin; break;
                        case 0xA: want = a | m; cc = model_logic(want, 8); keep = cin; break;
                        default: want = m; cc = model_logic(want, 8); keep = cin; break;
                        }
                        if (n == 5) {
                            cc = model_logic(a & m, 8);
                        }
                        steps(1);
                        got = b ? get_b() : get_a();
                        got_cc = get_cc() & mask;
                        checks++;
                        if (got != want || got_cc != ((cc | keep) & mask)) {
                            fprintf(stderr, "%c %s %s a=%02x m=%02x c=%u: got %02x cc=%02x want %02x cc=%02x\n",
                                    b ? 'B' : 'A', k_rows[row].name, k_modes[mi].name, a, m, cin,
                                    got, got_cc, want, (cc | keep) & mask);
                            failures++;
                        }
                    }
                }
            }
        }
    }
}

static void test_stores(void)
{
    for (int b = 0; b < 2; b++) {
        for (size_t mi = 1; mi < sizeof k_modes / sizeof *k_modes; mi++) {
            for (unsigned v = 0; v < 256; v += 0x7F) {
                start(C_FLAG | V_FLAG);
                place(&k_modes[mi], NULL, 0, b ? 0xC7 : 0x87, 0, 1);
                mem[k_modes[mi].addr] = 0xEE;
                b ? set_b(v) : set_a(v);
                steps(1);
                CHECK(mem[k_modes[mi].addr] == v);
                CHECK((get_cc() & NZVC) == (model_logic(v, 8) | C_FLAG));
            }
        }
    }
}

/* 16-bit forms: opcode, prefix bytes, register read and write. */
typedef struct {
    const char *name;
    uint8_t pre[1];
    int npre;
    unsigned op;       /* immediate form */
    int kind;          /* 0 sub, 1 add, 2 cmp, 3 load */
    unsigned (*get)(void);
    void (*set)(unsigned);
} wide_t;

static unsigned get_d16(void) { return get_d(); }
static unsigned get_x16(void) { return get_x(); }
static unsigned get_y16(void) { return get_y(); }
static unsigned get_u16(void) { return get_u(); }
static unsigned get_s16(void) { return get_s(); }

static const wide_t k_wide[] = {
    {"subd", {0}, 0, 0x83, 0, get_d16, set_d},
    {"addd", {0}, 0, 0xC3, 1, get_d16, set_d},
    {"ldd", {0}, 0, 0xCC, 3, get_d16, set_d},
    {"cmpx", {0}, 0, 0x8C, 2, get_x16, set_x},
    {"ldx", {0}, 0, 0x8E, 3, get_x16, set_x},
    {"ldu", {0}, 0, 0xCE, 3, get_u16, set_u},
    {"cmpd", {0x10}, 1, 0x83, 2, get_d16, set_d},
    {"cmpy", {0x10}, 1, 0x8C, 2, get_y16, set_y},
    {"ldy", {0x10}, 1, 0x8E, 3, get_y16, set_y},
    {"lds", {0x10}, 1, 0xCE, 3, get_s16, set_s},
    {"cmpu", {0x11}, 1, 0x83, 2, get_u16, set_u},
    {"cmps", {0x11}, 1, 0x8C, 2, get_s16, set_s},
};

static const unsigned k_wvals[][2] = {
    {0x0000, 0x0000}, {0x0001, 0xFFFF}, {0x7FFF, 0x0001}, {0x8000, 0x0001},
    {0x1234, 0x1234}, {0xFFFF, 0xFFFF}, {0x00FF, 0x0001}, {0xABCD, 0x1234},
};

static void test_wide_rows(void)
{
    for (size_t wi = 0; wi < sizeof k_wide / sizeof *k_wide; wi++) {
        const wide_t *w = &k_wide[wi];

        for (size_t mi = 0; mi < sizeof k_modes / sizeof *k_modes; mi++) {
            for (size_t vi = 0; vi < sizeof k_wvals / sizeof *k_wvals; vi++) {
                unsigned a = k_wvals[vi][0], m = k_wvals[vi][1];
                unsigned want = a, cc, got;
                unsigned mask = NZVC;

                start(0);
                place(&k_modes[mi], w->pre, w->npre, w->op, m, 2);
                w->set(a);
                if (w->set == set_x && k_modes[mi].addr == INDEX) {
                    mem[CODE + (unsigned)w->npre + 1] = 0xC4; /* ,U: X holds the operand */
                    set_u(INDEX);
                }
                switch (w->kind) {
                case 0: cc = model_sub(a, m, 0, 16, &want); break;
                case 1: cc = model_add(a, m, 0, 16, &want); break;
                case 2: cc = model_sub(a, m, 0, 16, &want); want = a; break;
                default: want = m; cc = model_logic(m, 16); break;
                }
                steps(1);
                got = w->get();
                checks++;
                if (got != want || (get_cc() & mask) != (cc & mask)) {
                    fprintf(stderr, "%s %s a=%04x m=%04x: got %04x cc=%02x want %04x cc=%02x\n", w->name,
                            k_modes[mi].name, a, m, got, get_cc() & mask, want, cc & mask);
                    failures++;
                }
            }
        }
    }
}

static void test_wide_stores(void)
{
    static const struct {
        const char *name;
        uint8_t pre;
        unsigned op;
        unsigned (*get)(void);
        void (*set)(unsigned);
    } st[] = {
        {"std", 0, 0xCD, get_d16, set_d}, {"stx", 0, 0x8F, get_x16, set_x},
        {"stu", 0, 0xCF, get_u16, set_u}, {"sty", 0x10, 0x8F, get_y16, set_y},
        {"sts", 0x10, 0xCF, get_s16, set_s},
    };

    for (size_t i = 0; i < sizeof st / sizeof *st; i++) {
        for (size_t mi = 1; mi < sizeof k_modes / sizeof *k_modes; mi++) {
            unsigned v = 0x8001, addr = k_modes[mi].addr;

            start(V_FLAG | C_FLAG);
            place(&k_modes[mi], &st[i].pre, st[i].pre != 0, st[i].op, 0, 2);
            st[i].set(v);
            if (st[i].set == set_x && addr == INDEX) {
                mem[CODE + (st[i].pre != 0) + 1] = 0xC4; /* ,U: X is the register stored */
                set_u(INDEX);
            }
            steps(1);
            CHECK(mem[addr] == 0x80 && mem[addr + 1] == 0x01);
            CHECK((get_cc() & NZVC) == (model_logic(v, 16) | C_FLAG));
        }
    }
}

/* Read-modify-write: direct is 0x00, indexed 0x60, extended 0x70. */
static const struct {
    const char *name;
    unsigned n;
} k_rmw[] = {
    {"neg", 0x0}, {"com", 0x3}, {"lsr", 0x4}, {"ror", 0x6}, {"asr", 0x7},
    {"asl", 0x8}, {"rol", 0x9}, {"dec", 0xA}, {"inc", 0xC}, {"tst", 0xD}, {"clr", 0xF},
};

static void test_rmw(void)
{
    static const unsigned vals[] = {0x00, 0x01, 0x7F, 0x80, 0xFF, 0x55};
    static const unsigned base[] = {0x00, 0x60, 0x70};
    static const mode_t6809 *const mode[] = {&k_modes[1], &k_modes[2], &k_modes[3]};

    for (size_t r = 0; r < sizeof k_rmw / sizeof *k_rmw; r++) {
        for (size_t mi = 0; mi < 3; mi++) {
            for (size_t vi = 0; vi < sizeof vals / sizeof *vals; vi++) {
                for (unsigned cin = 0; cin < 2; cin++) {
                    unsigned v = vals[vi], res = v, cc = 0, keep_c = 0;
                    unsigned n = k_rmw[r].n;
                    uint8_t *p = mem + CODE;

                    start(cin ? C_FLAG : 0);
                    *p++ = (uint8_t)(base[mi] + n);
                    for (int i = 0; i < mode[mi]->nbytes; i++) {
                        *p++ = mode[mi]->operand[i];
                    }
                    mem[mode[mi]->addr] = (uint8_t)v;
                    switch (n) {
                    case 0x0: cc = model_sub(0, v, 0, 8, &res); break;
                    case 0x3: res = ~v & 0xFF; cc = model_logic(res, 8) | C_FLAG; break;
                    case 0x4: res = v >> 1; cc = model_logic(res, 8) | (v & 1 ? C_FLAG : 0); break;
                    case 0x6: res = (v >> 1) | (cin << 7); cc = model_logic(res, 8) | (v & 1 ? C_FLAG : 0); break;
                    case 0x7: res = (v >> 1) | (v & 0x80); cc = model_logic(res, 8) | (v & 1 ? C_FLAG : 0); break;
                    case 0x8: res = (v << 1) & 0xFF; cc = model_logic(res, 8) | (v & 0x80 ? C_FLAG : 0) |
                              (((v >> 7) ^ (v >> 6)) & 1 ? V_FLAG : 0); break;
                    case 0x9: res = ((v << 1) | cin) & 0xFF; cc = model_logic(res, 8) | (v & 0x80 ? C_FLAG : 0) |
                              (((v >> 7) ^ (v >> 6)) & 1 ? V_FLAG : 0); break;
                    case 0xA: res = (v - 1) & 0xFF; cc = model_logic(res, 8) | (v == 0x80 ? V_FLAG : 0); keep_c = cin; break;
                    case 0xC: res = (v + 1) & 0xFF; cc = model_logic(res, 8) | (v == 0x7F ? V_FLAG : 0); keep_c = cin; break;
                    case 0xD: res = v; cc = model_logic(v, 8); keep_c = cin; break;
                    default: res = 0; cc = Z_FLAG; break;
                    }
                    steps(1);
                    checks++;
                    if (mem[mode[mi]->addr] != res || (get_cc() & NZVC) != (cc | (keep_c ? C_FLAG : 0))) {
                        fprintf(stderr, "%s %s v=%02x c=%u: got %02x cc=%02x want %02x cc=%02x\n", k_rmw[r].name,
                                mode[mi]->name, v, cin, mem[mode[mi]->addr], get_cc() & NZVC, res,
                                cc | (keep_c ? C_FLAG : 0));
                        failures++;
                    }
                }
            }
        }
    }
}

int main(void)
{
    test_accumulator_rows();
    test_stores();
    test_wide_rows();
    test_wide_stores();
    test_rmw();
    printf("m6809 modes: %d checks, %d failed\n", checks, failures);
    return failures || checks == 0;
}
