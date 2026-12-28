#include "arm.h"
#include "arm_host.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ARM2 instruction behaviour, from the ARM2 programmer's description: data
 * processing and shifts, flags, multiply, single and block transfers,
 * branches, software interrupt, interrupts and the VL86C020 coprocessor
 * registers. Programs are hand-assembled with the macros below and run on
 * 64 KB of flat memory. */

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

int arm_left;

#define MEM_SIZE 0x10000u
static uint8_t mem[MEM_SIZE];

UINT8 copro_arm2_read8(unsigned int addr) { return mem[addr % MEM_SIZE]; }

UINT32 copro_arm2_read32(unsigned int addr)
{
    UINT32 v;

    memcpy(&v, mem + (addr & 0xFFFCu), 4);
    switch (addr & 3u)
    {
    case 1: return v << 24 | v >> 8;
    case 2: return v << 16 | v >> 16;
    case 3: return v << 8 | v >> 24;
    default: return v;
    }
}

void copro_arm2_write8(unsigned int addr, UINT8 data) { mem[addr % MEM_SIZE] = data; }

void copro_arm2_write32(unsigned int addr, UINT32 data)
{
    memcpy(mem + (addr & 0xFFFCu), &data, 4);
}

/* Condition codes, data processing opcodes and shift types. */
enum { EQ, NE, CS, CC, MI, PL, VS, VC, HI, LS, GE, LT, GT, LE, AL, NV };
enum { AND, EOR, SUB, RSB, ADD, ADC, SBC, RSC, TST, TEQ, CMP, CMN, ORR, MOV, BIC, MVN };
enum { LSL, LSR, ASR, ROR };

#define IMM(rot, v) (1u << 25 | (unsigned)(rot) << 8 | (v))
#define SHI(rm, t, n) ((unsigned)(n) << 7 | (unsigned)(t) << 5 | (rm))
#define SHR(rm, t, rs) ((unsigned)(rs) << 8 | (unsigned)(t) << 5 | 1u << 4 | (rm))
#define DPC(c, op, s, rd, rn, o2) \
    ((unsigned)(c) << 28 | (unsigned)(op) << 21 | (unsigned)(s) << 20 | \
     (unsigned)(rn) << 16 | (unsigned)(rd) << 12 | (o2))
#define DP(op, s, rd, rn, o2) DPC(AL, op, s, rd, rn, o2)
#define MOVI(rd, v) DP(MOV, 0, rd, 0, IMM(0, v))
#define MUL(rd, rm, rs) ((unsigned)AL << 28 | (unsigned)(rd) << 16 | (unsigned)(rs) << 8 | 0x90u | (rm))
#define MULS(rd, rm, rs) (MUL(rd, rm, rs) | 1u << 20)
#define MLA(rd, rm, rs, rn) (MUL(rd, rm, rs) | 1u << 21 | (unsigned)(rn) << 12)
/* Single transfer: p pre-index, u up, b byte, w writeback, l load. */
#define SDT(p, u, b, w, l, rd, rn, off) \
    ((unsigned)AL << 28 | 1u << 26 | (unsigned)(p) << 24 | (unsigned)(u) << 23 | \
     (unsigned)(b) << 22 | (unsigned)(w) << 21 | (unsigned)(l) << 20 | \
     (unsigned)(rn) << 16 | (unsigned)(rd) << 12 | (off))
#define LDR(rd, rn, off) SDT(1, 1, 0, 0, 1, rd, rn, off)
#define STR(rd, rn, off) SDT(1, 1, 0, 0, 0, rd, rn, off)
/* Block transfer. */
#define BDT(p, u, s, w, l, rn, list) \
    ((unsigned)AL << 28 | 1u << 27 | (unsigned)(p) << 24 | (unsigned)(u) << 23 | \
     (unsigned)(s) << 22 | (unsigned)(w) << 21 | (unsigned)(l) << 20 | \
     (unsigned)(rn) << 16 | (list))
#define BR(c, link, words) \
    ((unsigned)(c) << 28 | 5u << 25 | (unsigned)(link) << 24 | ((unsigned)(words) & 0xFFFFFFu))

#define NOP DP(MOV, 0, 0, 0, SHI(0, LSL, 0)) /* MOV R0,R0 */

static void load(unsigned addr, const unsigned *code, size_t n)
{
    memcpy(mem + addr, code, n * sizeof *code);
}

#define PROGRAM(...)                                                    \
    do                                                                  \
    {                                                                   \
        const unsigned code_[] = {__VA_ARGS__};                  \
        load(0x100, code_, sizeof code_ / sizeof code_[0]);             \
        start(sizeof code_ / sizeof code_[0]);                          \
    } while (0)

/* In SVC mode R0 to R12 are the plain registers. */
static UINT32 r(int i) { return m_sArmRegister[i]; }
static void set_r(int i, UINT32 v) { m_sArmRegister[i] = v; }
static UINT32 psr(void) { return arm2_getR15() & 0xFC000003u; }
static unsigned pc(void) { return arm2_getR15() & 0x03FFFFFCu; }

#define N_FLAG 0x80000000u
#define Z_FLAG 0x40000000u
#define C_FLAG 0x20000000u
#define V_FLAG 0x10000000u
#define FLAGS 0xF0000000u

static void run(int n)
{
    arm_left = n;
    arm2_execute_run(n);
}

/* Reset and point the processor at the program with the interrupts masked
 * (as it comes out of reset), then run the whole of it. */
static void start(size_t n)
{
    arm2_device_reset();
    m_sArmRegister[15] = (m_sArmRegister[15] & ~0x03FFFFFCu) | 0x100u;
    run((int)n);
}

static void restart(unsigned flags)
{
    arm2_device_reset();
    m_sArmRegister[15] = (m_sArmRegister[15] & 0x0FFFFFFFu) | flags;
}

static void test_reset(void)
{
    memset(mem, 0, sizeof mem);
    arm2_device_reset();
    /* Supervisor mode, both interrupts off, PC 0. */
    CHECK((arm2_getR15() & 3u) == 3u);
    CHECK((arm2_getR15() & 0x0C000000u) == 0x0C000000u);
    CHECK(pc() == 0);
    CHECK((arm2_getR15() & FLAGS) == 0);
}

static void test_mov_and_rotated_immediates(void)
{
    PROGRAM(DP(MOV, 0, 0, 0, IMM(4, 0xFF)),   /* 0xFF000000 */
            DP(MOV, 0, 1, 0, IMM(1, 0x03)),   /* 3 ror 2 = 0xC0000000 */
            DP(MVN, 0, 2, 0, IMM(0, 0x0F)),   /* ~0xF */
            MOVI(3, 0x7F));
    CHECK(r(0) == 0xFF000000u);
    CHECK(r(1) == 0xC0000000u);
    CHECK(r(2) == 0xFFFFFFF0u);
    CHECK(r(3) == 0x7F);
    CHECK(pc() == 0x110);
}

static void test_arithmetic_flags(void)
{
    /* ADDS: 0x80000000 + 0x80000000 = 0 with carry out and overflow. */
    set_r(0, 0);
    PROGRAM(DP(MOV, 0, 0, 0, IMM(1, 0x02)),   /* 0x80000000 */
            DP(ADD, 1, 1, 0, SHI(0, LSL, 0)));
    CHECK(r(1) == 0);
    CHECK((psr() & FLAGS) == (Z_FLAG | C_FLAG | V_FLAG));

    /* 0x7FFFFFFF + 1 overflows into the sign. */
    PROGRAM(DP(MVN, 0, 0, 0, IMM(1, 0x02)),   /* ~0x80000000 */
            DP(ADD, 1, 1, 0, IMM(0, 1)));
    CHECK(r(1) == 0x80000000u);
    CHECK((psr() & FLAGS) == (N_FLAG | V_FLAG));

    /* SUBS sets carry when there is no borrow. */
    PROGRAM(MOVI(0, 5), DP(SUB, 1, 1, 0, IMM(0, 5)));
    CHECK(r(1) == 0 && (psr() & FLAGS) == (Z_FLAG | C_FLAG));
    PROGRAM(MOVI(0, 5), DP(SUB, 1, 1, 0, IMM(0, 6)));
    CHECK(r(1) == 0xFFFFFFFFu && (psr() & FLAGS) == N_FLAG);
    /* RSB reverses the operands. */
    PROGRAM(MOVI(0, 5), DP(RSB, 0, 1, 0, IMM(0, 9)));
    CHECK(r(1) == 4);

    /* CMP and CMN set flags only. */
    PROGRAM(MOVI(0, 7), DP(CMP, 1, 0, 0, IMM(0, 7)));
    CHECK(r(0) == 7 && (psr() & FLAGS) == (Z_FLAG | C_FLAG));
    PROGRAM(MOVI(0, 1), DP(CMN, 1, 0, 0, IMM(4, 0xFF)));
    CHECK(r(0) == 1 && (psr() & FLAGS) == N_FLAG);
}

static void test_carry_chain(void)
{
    /* A 64-bit add and subtract: low words then high words with the carry. */
    PROGRAM(DP(MVN, 0, 0, 0, IMM(0, 0)),       /* R0 = FFFFFFFF */
            MOVI(1, 0),
            MOVI(2, 1),
            MOVI(3, 0),
            DP(ADD, 1, 4, 0, SHI(2, LSL, 0)),  /* low: carry out */
            DP(ADC, 0, 5, 1, SHI(3, LSL, 0))); /* high = 0 + 0 + C */
    CHECK(r(4) == 0 && r(5) == 1);

    PROGRAM(MOVI(0, 0), MOVI(1, 1),
            DP(SUB, 1, 2, 0, SHI(1, LSL, 0)),    /* 0 - 1: borrow */
            MOVI(3, 5), MOVI(4, 0),
            DP(SBC, 0, 5, 3, SHI(4, LSL, 0)));   /* 5 - 0 - 1 */
    CHECK(r(2) == 0xFFFFFFFFu && r(5) == 4);
    /* RSC: operand2 - Rn - !C */
    PROGRAM(MOVI(0, 3), DP(CMP, 1, 0, 0, IMM(0, 1)), /* C set */
            DP(RSC, 0, 1, 0, IMM(0, 10)));
    CHECK(r(1) == 7);
}

static void test_logic(void)
{
    set_r(0, 0);
    PROGRAM(MOVI(0, 0xF0), MOVI(1, 0x3C),
            DP(AND, 0, 2, 0, SHI(1, LSL, 0)),
            DP(EOR, 0, 3, 0, SHI(1, LSL, 0)),
            DP(ORR, 0, 4, 0, SHI(1, LSL, 0)),
            DP(BIC, 0, 5, 0, SHI(1, LSL, 0)));
    CHECK(r(2) == 0x30 && r(3) == 0xCC && r(4) == 0xFC && r(5) == 0xC0);

    /* TST and TEQ set Z; logical S operations leave V alone. */
    PROGRAM(MOVI(0, 0xF0), DP(TST, 1, 0, 0, IMM(0, 0x0F)));
    CHECK((psr() & Z_FLAG) != 0);
    PROGRAM(MOVI(0, 0x55), DP(TEQ, 1, 0, 0, IMM(0, 0x55)));
    CHECK((psr() & Z_FLAG) != 0);
    /* MOVS with a negative result sets N. */
    PROGRAM(DP(MVN, 1, 0, 0, IMM(0, 0)));
    CHECK((psr() & (N_FLAG | Z_FLAG)) == N_FLAG);
}

static void test_shifts(void)
{
    /* The shifter's carry out goes to C on logical S operations. */
    PROGRAM(DP(MVN, 0, 0, 0, IMM(0, 0)),          /* FFFFFFFF */
            DP(MOV, 1, 1, 0, SHI(0, LSL, 4)),      /* FFFFFFF0, C = bit 28 */
            DP(MOV, 0, 2, 0, SHI(0, LSR, 4)),
            DP(MOV, 0, 3, 0, SHI(0, ASR, 4)));
    CHECK(r(1) == 0xFFFFFFF0u && (psr() & C_FLAG) != 0);
    CHECK(r(2) == 0x0FFFFFFFu && r(3) == 0xFFFFFFFFu);

    /* LSR #0 means LSR #32, ASR #0 means ASR #32. */
    PROGRAM(DP(MVN, 0, 0, 0, IMM(0, 0)),
            DP(MOV, 1, 1, 0, SHI(0, LSR, 0)));
    CHECK(r(1) == 0 && (psr() & (Z_FLAG | C_FLAG)) == (Z_FLAG | C_FLAG));
    PROGRAM(DP(MVN, 0, 0, 0, IMM(0, 0)),
            DP(MOV, 1, 1, 0, SHI(0, ASR, 0)));
    CHECK(r(1) == 0xFFFFFFFFu && (psr() & C_FLAG) != 0);
    PROGRAM(MOVI(0, 0x40), DP(MOV, 0, 1, 0, SHI(0, ASR, 0)));
    CHECK(r(1) == 0);

    /* ROR #0 is RRX: rotate right one place through the carry. */
    PROGRAM(MOVI(0, 3), DP(CMP, 1, 0, 0, IMM(0, 1)),    /* C = 1 */
            DP(MOV, 1, 1, 0, SHI(0, ROR, 0)));
    CHECK(r(1) == 0x80000001u && (psr() & C_FLAG) != 0);
    PROGRAM(MOVI(0, 0x81), DP(MOV, 0, 1, 0, SHI(0, ROR, 8)));
    CHECK(r(1) == 0x81000000u);

    /* Shift by a register uses its low byte; zero leaves it alone. */
    PROGRAM(MOVI(0, 1), MOVI(1, 8),
            DP(MOV, 0, 2, 0, SHR(0, LSL, 1)),
            MOVI(3, 0),
            DP(MOV, 0, 4, 0, SHR(0, LSL, 3)),
            MOVI(5, 32),
            DP(MOV, 0, 6, 0, SHR(0, LSL, 5)),
            DP(MOV, 0, 7, 0, SHR(0, LSR, 5)));
    CHECK(r(2) == 0x100 && r(4) == 1 && r(6) == 0 && r(7) == 0);
}

static void test_multiply(void)
{
    PROGRAM(MOVI(0, 6), MOVI(1, 7), MUL(2, 0, 1),
            MOVI(3, 100), MLA(4, 0, 1, 3));
    CHECK(r(2) == 42 && r(4) == 142);
    PROGRAM(DP(MVN, 0, 0, 0, IMM(0, 0)), MOVI(1, 2), MULS(2, 0, 1));
    CHECK(r(2) == 0xFFFFFFFEu && (psr() & (N_FLAG | Z_FLAG)) == N_FLAG);
    PROGRAM(MOVI(0, 0), MOVI(1, 2), MULS(2, 0, 1));
    CHECK(r(2) == 0 && (psr() & Z_FLAG) != 0);
}

static void test_conditions(void)
{
    /* Each condition gates a MOV on the flags a CMP leaves. Compare 3 with
     * 5: N set, C clear, Z clear, V clear. */
    static const struct { int cond; int taken_lt; } t[] = {
        {EQ, 0}, {NE, 1}, {CS, 0}, {CC, 1}, {MI, 1}, {PL, 0}, {VS, 0},
        {VC, 1}, {HI, 0}, {LS, 1}, {GE, 0}, {LT, 1}, {GT, 0}, {LE, 1},
        {AL, 1}, {NV, 0}};

    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
    {
        PROGRAM(MOVI(0, 3), DP(CMP, 1, 0, 0, IMM(0, 5)), MOVI(1, 0),
                DPC(t[i].cond, MOV, 0, 1, 0, IMM(0, 1)));
        CHECK(r(1) == (UINT32)t[i].taken_lt);
    }
    /* Compare 5 with 3: C set. */
    PROGRAM(MOVI(0, 5), DP(CMP, 1, 0, 0, IMM(0, 3)), MOVI(1, 0),
            DPC(HI, MOV, 0, 1, 0, IMM(0, 1)));
    CHECK(r(1) == 1);
    /* Signed overflow: 0x80000000 - 1 leaves V set and N clear, so LT. */
    PROGRAM(DP(MOV, 0, 0, 0, IMM(1, 2)), DP(CMP, 1, 0, 0, IMM(0, 1)),
            MOVI(1, 0), DPC(LT, MOV, 0, 1, 0, IMM(0, 1)),
            MOVI(2, 0), DPC(VS, MOV, 0, 2, 0, IMM(0, 1)));
    CHECK(r(1) == 1 && r(2) == 1);
}

static void test_branches(void)
{
    /* B skips one instruction: offset is in words from PC + 8. */
    PROGRAM(BR(AL, 0, 0), MOVI(0, 1), MOVI(1, 2));
    CHECK(r(0) == 0 && r(1) == 2);

    /* BL leaves the return address (the next instruction) in R14. */
    memset(mem, 0, sizeof mem);
    load(0x100, (const unsigned[]){BR(AL, 1, 2), MOVI(0, 9), NOP, MOVI(1, 3)}, 4);
    arm2_device_reset();
    m_sArmRegister[15] = (m_sArmRegister[15] & ~0x03FFFFFCu) | 0x100u;
    run(1);
    CHECK(pc() == 0x110);
    CHECK((m_sArmRegister[26] & 0x03FFFFFCu) == 0x104u);

    /* A backward branch to itself loops. */
    PROGRAM(BR(AL, 0, 0xFFFFFE));
    CHECK(pc() == 0x100);
    /* A branch not taken falls through. */
    PROGRAM(MOVI(0, 1), DP(CMP, 1, 0, 0, IMM(0, 2)), BR(EQ, 0, 5), MOVI(1, 4));
    CHECK(r(1) == 4);
}

static void test_single_transfers(void)
{
    memset(mem, 0, sizeof mem);
    set_r(1, 0);
    PROGRAM(DP(MOV, 0, 1, 0, IMM(12, 0x20)),     /* R1 = 0x2000 */
            DP(MVN, 0, 0, 0, IMM(0, 0x21)),      /* R0 = ~0x21 */
            STR(0, 1, 4),
            LDR(2, 1, 4));
    CHECK(r(2) == 0xFFFFFFDEu);
    CHECK(mem[0x2004] == 0xDE && mem[0x2007] == 0xFF);

    /* Byte store takes the low byte, byte load clears the rest. */
    PROGRAM(DP(MOV, 0, 1, 0, IMM(12, 0x20)),
            DP(MVN, 0, 0, 0, IMM(0, 0)),
            SDT(1, 1, 1, 0, 0, 0, 1, 9),
            SDT(1, 1, 1, 0, 1, 2, 1, 9));
    CHECK(mem[0x2009] == 0xFF && mem[0x200A] == 0);
    CHECK(r(2) == 0xFF);

    /* Pre-index with writeback, post-index, and a down offset. */
    mem[0x2010] = 0x11; mem[0x2020] = 0x22;
    PROGRAM(DP(MOV, 0, 1, 0, IMM(12, 0x20)),
            SDT(1, 1, 0, 1, 1, 2, 1, 0x10),      /* LDR R2,[R1,#&10]! */
            SDT(0, 1, 0, 0, 1, 3, 1, 0x10),      /* LDR R3,[R1],#&10 */
            SDT(1, 0, 0, 0, 1, 4, 1, 0x10));     /* LDR R4,[R1,#-&10] */
    CHECK(r(2) == 0x11 && r(3) == 0x11 && r(1) == 0x2020);
    CHECK(r(4) == 0x11);

    /* Register offset with a scaled index. */
    mem[0x2020] = 0x77;
    PROGRAM(DP(MOV, 0, 1, 0, IMM(12, 0x20)),
            MOVI(2, 0x10),
            SDT(1, 1, 0, 0, 1, 3, 1, 0) | 1u << 25 | SHI(2, LSL, 1));
    CHECK(r(3) == 0x77);

    /* An unaligned word load rotates the word so the addressed byte is in
     * the low byte. */
    mem[0x2100] = 0x01; mem[0x2101] = 0x02; mem[0x2102] = 0x03; mem[0x2103] = 0x04;
    PROGRAM(DP(MOV, 0, 1, 0, IMM(12, 0x21)),
            LDR(2, 1, 1));
    CHECK(r(2) == 0x01040302u);
}

static void test_block_transfers(void)
{
    /* STMDB SP!,{R0-R2,R14}; LDMIA SP!,{R4-R6,R7} round trip. */
    memset(mem, 0, sizeof mem);
    PROGRAM(DP(MOV, 0, 5, 0, IMM(12, 0x30)),                 /* base 0x3000 */
            MOVI(0, 10), MOVI(1, 11), MOVI(2, 12),
            BDT(1, 0, 0, 1, 0, 5, 0x0007),                   /* STMDB R5!,{R0-R2} */
            BDT(0, 1, 0, 1, 1, 5, 0x01C0));                  /* LDMIA R5!,{R6-R8} */
    CHECK(mem[0x2FF4] == 10 && mem[0x2FF8] == 11 && mem[0x2FFC] == 12);
    CHECK(r(6) == 10 && r(7) == 11 && r(8) == 12);
    CHECK(r(5) == 0x3000);

    /* Registers go to ascending addresses, lowest register first. */
    PROGRAM(DP(MOV, 0, 5, 0, IMM(12, 0x30)),
            MOVI(0, 1), MOVI(1, 2), MOVI(2, 3),
            BDT(0, 1, 0, 0, 0, 5, 0x0007),                   /* STMIA R5,{R0-R2} */
            BDT(0, 1, 0, 0, 1, 5, 0x0700));                  /* LDMIA R5,{R8-R10} */
    CHECK(mem[0x3000] == 1 && mem[0x3004] == 2 && mem[0x3008] == 3);
    CHECK(r(8) == 1 && r(9) == 2 && r(10) == 3);

    /* Increment before (STMIB) and decrement after (STMDA). */
    memset(mem + 0x3000, 0, 64);
    PROGRAM(DP(MOV, 0, 5, 0, IMM(12, 0x30)), MOVI(0, 0x55),
            BDT(1, 1, 0, 0, 0, 5, 0x0001));                  /* STMIB */
    CHECK(mem[0x3004] == 0x55 && mem[0x3000] == 0);
    PROGRAM(DP(MOV, 0, 5, 0, IMM(12, 0x30)), MOVI(0, 0x66),
            BDT(0, 0, 0, 0, 0, 5, 0x0001));                  /* STMDA */
    CHECK(mem[0x3000] == 0x66);
}

static void test_software_interrupt(void)
{
    /* SWI enters supervisor mode at 8 with the return address in R14. */
    memset(mem, 0, sizeof mem);
    restart(0);
    m_sArmRegister[15] = 0x100u | 0u; /* user mode, interrupts enabled */
    load(0x100, (const unsigned[]){(unsigned)AL << 28 | 0xFu << 24 | 0x42u}, 1);
    run(1);
    CHECK((arm2_getR15() & 3u) == 3u);
    CHECK(pc() == 0x8);
    CHECK((arm2_getR15() & 0x08000000u) != 0); /* IRQs masked */
    CHECK((m_sArmRegister[26] & 0x03FFFFFCu) == 0x104u);
}

static void test_interrupts(void)
{
    /* With interrupts enabled in user mode, IRQ vectors to 0x18 and FIQ to
     * 0x1C, each in its own mode with the interrupts masked. */
    memset(mem, 0, sizeof mem);
    arm2_device_reset();
    m_sArmRegister[15] = 0x100u; /* user mode, I and F clear */
    arm2_execute_set_input(ARM_IRQ_LINE, 1);
    CHECK((arm2_getR15() & 3u) == 2u);
    CHECK(pc() == 0x18);
    CHECK((arm2_getR15() & 0x08000000u) != 0);
    CHECK((m_sArmRegister[24] & 0x03FFFFFCu) == 0x104u); /* R14_irq */

    arm2_device_reset();
    m_sArmRegister[15] = 0x100u;
    arm2_execute_set_input(ARM_FIRQ_LINE, 1);
    CHECK((arm2_getR15() & 3u) == 1u);
    CHECK(pc() == 0x1C);
    CHECK((arm2_getR15() & 0x0C000000u) == 0x0C000000u);

    /* Masked interrupts wait. */
    arm2_device_reset();
    m_sArmRegister[15] = 0x100u | 0x08000000u;
    arm2_execute_set_input(ARM_IRQ_LINE, 1);
    CHECK((arm2_getR15() & 3u) == 0u && pc() == 0x100);
    /* Lowering the line withdraws a request that was held off. */
    arm2_execute_set_input(ARM_IRQ_LINE, 0);
    m_sArmRegister[15] &= ~0x08000000u;
    arm2_execute_set_input(ARM_IRQ_LINE, 0);
    CHECK(pc() == 0x100);
}

static void test_copro_registers(void)
{
    /* MRC of register 0 reads the VL86C020 ID; other registers keep what
     * MCR wrote. */
    PROGRAM(0xEE100010u | 0u << 16 | 1u << 12,          /* MRC cp,0,R1,c0 */
            MOVI(2, 0x5A),
            0xEE000010u | 3u << 16 | 2u << 12,          /* MCR c3,R2 */
            0xEE100010u | 3u << 16 | 4u << 12,          /* MRC R4,c3 */
            0xEE000010u | 0u << 16 | 2u << 12,          /* MCR c0,R2: ignored */
            0xEE100010u | 0u << 16 | 5u << 12);
    CHECK(r(1) == 0x41560300u);
    CHECK(r(4) == 0x5A);
    CHECK(r(5) == 0x41560300u);
}

static void test_undefined_and_never(void)
{
    /* NV never executes, and an undefined instruction is stepped over. */
    PROGRAM(DPC(NV, MOV, 0, 0, 0, IMM(0, 9)), 0xE6000010u, MOVI(1, 1));
    CHECK(r(0) == 0 && r(1) == 1);
}

static void test_psr_in_r15(void)
{
    /* TEQP R15,#0 in supervisor mode loads the operand as the flags, mode
     * and interrupt masks: user mode, interrupts enabled, PC unchanged. */
    PROGRAM(DP(TEQ, 1, 15, 15, IMM(0, 0)));
    CHECK((arm2_getR15() & 3u) == 0u);
    CHECK((arm2_getR15() & 0xFC000000u) == 0);
    CHECK(pc() == 0x104);
    PROGRAM(DP(TEQ, 1, 15, 15, IMM(2, 0xFF)));    /* 0xF000000F */
    CHECK((arm2_getR15() & 3u) == 3u);
    CHECK((arm2_getR15() & FLAGS) == FLAGS);

    /* In user mode the same instruction changes the flags only. */
    memset(mem + 0x100, 0, 64);
    load(0x100, (const unsigned[]){DP(TEQ, 1, 15, 15, IMM(2, 0xFF))}, 1);
    arm2_device_reset();
    m_sArmRegister[15] = 0x100u;
    run(1);
    CHECK((arm2_getR15() & 3u) == 0u);
    CHECK((arm2_getR15() & FLAGS) == FLAGS);
    CHECK((arm2_getR15() & 0x0C000000u) == 0);

    /* Reading R15 as an operand gives the address of the instruction plus
     * eight, with the flags in the top bits. */
    PROGRAM(DP(MOV, 0, 1, 0, SHI(15, LSL, 0)));
    CHECK((r(1) & 0x03FFFFFCu) == 0x108u);
}

int main(void)
{
    test_reset();
    test_mov_and_rotated_immediates();
    test_arithmetic_flags();
    test_carry_chain();
    test_logic();
    test_shifts();
    test_multiply();
    test_conditions();
    test_branches();
    test_single_transfers();
    test_block_transfers();
    test_software_interrupt();
    test_interrupts();
    test_copro_registers();
    test_undefined_and_never();
    test_psr_in_r15();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("arm2 tests passed\n");
    return 0;
}
