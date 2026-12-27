/* Bus-level behaviour of the qe6502 core on every model the machines use:
 * the addresses of dummy reads and writes, which hit hardware registers on
 * the real machines, NMI taking over a BRK or an IRQ at the vector fetch,
 * the B flag on the stack, and interrupt recognition after RTI.
 *
 * A trace is one word per bus cycle: R or W, then the address in hex.
 */
#include <stdio.h>
#include <string.h>

#include <qe6502/qe6502.h>

static int failures;
static uint8_t ram[0x10000];

typedef struct
{
    const char *name;
    uint8_t model;
} model_t;

static const model_t k_models[] = {
    { "nmos", qe6502_model_nmos },
    { "65c12", qe6502_model_65c12 },
    { "wdc", qe6502_model_wdc },
    { "rw", qe6502_model_rw },
};
#define N_MODELS (sizeof(k_models) / sizeof(k_models[0]))

static void reset_ram(void)
{
    memset(ram, 0xEA, sizeof(ram));
    ram[0xFFFE] = 0x00; ram[0xFFFF] = 0x03; /* IRQ and BRK: $0300 */
    ram[0xFFFA] = 0x00; ram[0xFFFB] = 0x04; /* NMI: $0400 */
    ram[0x300] = 0x40;                      /* handlers are an RTI */
    ram[0x400] = 0x40;
}

static void check(const model_t *m, const char *name, const char *got,
                  const char *want)
{
    if (strcmp(got, want) != 0)
    {
        printf("FAIL %s %s:\n  got  %s\n  want %s\n", m->name, name, got, want);
        failures++;
    }
}

static qe6502_tick_t step(qe6502_t *cpu, qe6502_tick_t tick, char *trace,
                          size_t n)
{
    size_t used = strlen(trace);
    uint8_t data;

    snprintf(trace + used, n - used, "%s%c%04X", used != 0 ? " " : "",
             qe6502_is_write(tick) != 0u ? 'W' : 'R', tick.address);
    if (qe6502_is_write(tick) != 0u)
    {
        ram[tick.address] = tick.bus;
        data = tick.bus;
    }
    else
    {
        data = ram[tick.address];
    }
    return qe6502_tick(cpu, data);
}

/* Cycles of the one instruction at $0200, the next fetch excluded. */
static void instruction(const model_t *m, const char *name, const char *nmos,
                        const char *cmos)
{
    qe6502_t cpu = qe6502_setup(m->model);
    qe6502_tick_t tick;
    char trace[160] = "";
    unsigned i;

    qe6502_set_s(&cpu, 0xFF);
    qe6502_set_x(&cpu, 0x20);
    qe6502_set_y(&cpu, 0x20);
    qe6502_set_p(&cpu, 0x24);
    tick = qe6502_goto(&cpu, 0x200);
    for (i = 0; i < 12; i++)
    {
        if (i != 0 && qe6502_is_fetch(tick) != 0u)
        {
            break;
        }
        tick = step(&cpu, tick, trace, sizeof(trace));
    }
    check(m, name, trace, m->model == qe6502_model_nmos ? nmos : cmos);
}

static void dummy_cycles(const model_t *m)
{
    reset_ram();
    ram[0x200] = 0xBD; ram[0x201] = 0xF0; ram[0x202] = 0x10; /* LDA $10F0,X */
    instruction(m, "LDA abs,X over a page",
                "R0200 R0201 R0202 R1010 R1110",
                "R0200 R0201 R0202 R0202 R1110");
    ram[0x200] = 0x9D;                                        /* STA $10F0,X */
    instruction(m, "STA abs,X",
                "R0200 R0201 R0202 R1010 W1110",
                "R0200 R0201 R0202 R0202 W1110");
    ram[0x200] = 0xB5; ram[0x201] = 0x30;                     /* LDA $30,X */
    instruction(m, "LDA zp,X reads the base first",
                "R0200 R0201 R0030 R0050", "R0200 R0201 R0030 R0050");
    ram[0x200] = 0xEE; ram[0x201] = 0x00; ram[0x202] = 0x10; /* INC $1000 */
    instruction(m, "INC abs writes the old value, then the new",
                "R0200 R0201 R0202 R1000 W1000 W1000",
                "R0200 R0201 R0202 R1000 R1000 W1000");
    ram[0x200] = 0x20; ram[0x201] = 0x00; ram[0x202] = 0x03; /* JSR $0300 */
    instruction(m, "JSR reads the stack before pushing",
                "R0200 R0201 R01FF W01FF W01FE R0202",
                "R0200 R0201 R01FF W01FF W01FE R0202");
    ram[0x200] = 0x48;                                        /* PHA */
    instruction(m, "PHA reads the next byte", "R0200 R0201 W01FF",
                "R0200 R0201 W01FF");
}

/* Run the opcode at $0200 with the inputs raised before tick irq_at and
 * nmi_at (-1: never) for as many cycles as the wanted trace has, and check
 * the trace and the B and unused bits of the status pushed at $01FD. */
static void interrupts(const model_t *m, const char *name, uint8_t opcode,
                       uint8_t p, int irq_at, int nmi_at, const char *want,
                       uint8_t pushed_p)
{
    qe6502_t cpu = qe6502_setup(m->model);
    qe6502_tick_t tick;
    char trace[200] = "";
    unsigned cycles = 1;
    const char *c;
    unsigned i;

    for (c = want; *c != '\0'; c++)
    {
        cycles += *c == ' ';
    }
    reset_ram();
    ram[0x200] = opcode;
    qe6502_set_s(&cpu, 0xFF);
    qe6502_set_p(&cpu, p);
    tick = qe6502_goto(&cpu, 0x200);
    for (i = 0; i < cycles; i++)
    {
        if ((int)i == irq_at)
        {
            qe6502_irq_assert(&cpu, 1);
        }
        if ((int)i == nmi_at)
        {
            qe6502_nmi_assert(&cpu, 1);
        }
        tick = step(&cpu, tick, trace, sizeof(trace));
    }
    check(m, name, trace, want);
    if ((ram[0x1FD] & 0x30u) != pushed_p)
    {
        printf("FAIL %s %s: pushed P %02X, want B and unused bits %02X\n",
               m->name, name, ram[0x1FD], pushed_p);
        failures++;
    }
}

static void hijack(const model_t *m)
{
    static const char brk[] = "R0200 R0201 W01FF W01FE W01FD RFFFE RFFFF";
    static const char brk_nmi[] = "R0200 R0201 W01FF W01FE W01FD RFFFA RFFFB";
    static const char irq[] =
        "R0200 R0201 R0201 R0201 W01FF W01FE W01FD RFFFE RFFFF";
    const int nmos = m->model == qe6502_model_nmos;
    static const char irq_nmi[] =
        "R0200 R0201 R0201 R0201 W01FF W01FE W01FD RFFFA RFFFB";

    interrupts(m, "brk", 0x00, 0x20, -1, -1, brk, 0x30);
    interrupts(m, "brk, irq during it keeps the vector and B", 0x00, 0x20, 2,
               -1, brk, 0x30);
    /* The NMOS part lets an NMI that arrives before the vector fetch take
     * over; the CMOS parts finish the BRK or IRQ first (Dormann's interrupt
     * test checks the same). */
    interrupts(m, "brk, nmi before the vector fetch, B set on the stack",
               0x00, 0x20, -1, 3, nmos ? brk_nmi : brk, 0x30);
    interrupts(m, "brk, nmi after the vector fetch is too late", 0x00, 0x20,
               -1, 6, brk, 0x30);
    interrupts(m, "irq", 0xEA, 0x20, 0, -1, irq, 0x20);
    interrupts(m, "irq, nmi before the vector fetch, B clear on the stack",
               0xEA, 0x20, 0, 4, nmos ? irq_nmi : irq, 0x20);
    interrupts(m, "irq, nmi after the vector fetch is too late", 0xEA, 0x20, 0,
               8, irq, 0x20);
}

/* RTI to I=0 with an IRQ already waiting: the IRQ is taken before the
 * instruction at the return address, which is where the sequence starts. */
static void rti(const model_t *m)
{
    qe6502_t cpu = qe6502_setup(m->model);
    qe6502_tick_t tick;
    char trace[200] = "";
    int i;

    reset_ram();
    ram[0x200] = 0x40;
    ram[0x1FD] = 0x20; ram[0x1FE] = 0x50; ram[0x1FF] = 0x02;
    qe6502_set_s(&cpu, 0xFC);
    qe6502_set_p(&cpu, 0x24);
    qe6502_irq_assert(&cpu, 1);
    tick = qe6502_goto(&cpu, 0x200);
    for (i = 0; i < 20; i++)
    {
        if (i != 0 && qe6502_is_fetch(tick) != 0u && tick.address >= 0x300)
        {
            break;
        }
        tick = step(&cpu, tick, trace, sizeof(trace));
    }
    check(m, "rti with a pending irq", trace,
          "R0200 R0201 R01FC R01FD R01FE R01FF R0250 R0250 W01FF W01FE W01FD "
          "RFFFE RFFFF");
}

int main(void)
{
    size_t i;

    for (i = 0; i < N_MODELS; i++)
    {
        dummy_cycles(&k_models[i]);
        hijack(&k_models[i]);
        rti(&k_models[i]);
    }
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("bus ok\n");
    return 0;
}
