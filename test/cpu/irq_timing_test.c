/* Interrupt recognition timing of the qe6502 core, on every model the
 * machines use. The CPU polls its interrupt inputs at the end of the
 * penultimate cycle of an instruction, so a line that rises later is taken
 * one instruction late; CLI, SEI and PLP change I after that poll; a taken
 * branch that stays in its page skips the poll that follows its operand
 * fetch; NMI is an edge.
 *
 * Each case lists the instruction fetches it expects. The first cycle of an
 * interrupt sequence is also a fetch, at the address the sequence will
 * return to, and the handler's first fetch follows it.
 */
#include <stdio.h>
#include <string.h>

#include <qe6502/qe6502.h>

static int failures;
static uint8_t ram[0x10000];

typedef struct
{
    const char *name;
    uint16_t start;
    uint8_t p;         /* status before the first instruction */
    uint8_t s;
    int irq_at;        /* tick before which IRQ is raised, -1 never */
    int nmi_at;
    int nmi_off;
    unsigned ticks;
    const char *want;  /* fetch addresses, space separated */
} case_t;

static const uint8_t k_models[] = { qe6502_model_nmos, qe6502_model_65c12,
                                    qe6502_model_wdc };

static void setup(void)
{
    memset(ram, 0xEA, sizeof(ram));
    ram[0xFFFE] = 0x00;
    ram[0xFFFF] = 0x03;
    ram[0xFFFA] = 0x00;
    ram[0xFFFB] = 0x04;
    ram[0x300] = 0x40; /* RTI */
    ram[0x400] = 0x40;
}

static void run_case(uint8_t model, const case_t *c)
{
    qe6502_t cpu = qe6502_setup(model);
    qe6502_tick_t tick;
    char got[160];
    size_t n = 0;
    unsigned i;

    qe6502_set_s(&cpu, c->s);
    qe6502_set_p(&cpu, c->p);
    tick = qe6502_goto(&cpu, c->start);
    got[0] = '\0';
    for (i = 0; i < c->ticks; i++)
    {
        uint8_t data;

        if ((int)i == c->irq_at)
        {
            qe6502_irq_assert(&cpu, 1);
        }
        if ((int)i == c->nmi_at)
        {
            qe6502_nmi_assert(&cpu, 1);
        }
        if ((int)i == c->nmi_off)
        {
            qe6502_nmi_assert(&cpu, 0);
        }
        if (qe6502_is_fetch(tick) != 0u && n + 6 < sizeof(got))
        {
            n += (size_t)snprintf(got + n, sizeof(got) - n, "%s%04X",
                                  n != 0 ? " " : "", tick.address);
        }
        if (qe6502_is_write(tick) != 0u)
        {
            ram[tick.address] = tick.bus;
            data = tick.bus;
        }
        else
        {
            data = ram[tick.address];
        }
        tick = qe6502_tick(&cpu, data);
    }
    if (strcmp(got, c->want) != 0)
    {
        printf("FAIL model %u %s: got %s, want %s\n", model, c->name, got,
               c->want);
        failures++;
    }
}

int main(void)
{
    /* I flag set by 0x24, clear by 0x20. */
    static const case_t cases[] = {
        { "nop, irq before its poll", 0x200, 0x20, 0xFF, 0, -1, -1, 14,
          "0200 0201 0300" },
        { "nop, irq after its poll", 0x200, 0x20, 0xFF, 1, -1, -1, 14,
          "0200 0201 0202 0300" },
        { "cli delays a pending irq", 0x200, 0x24, 0xFF, 0, -1, -1, 16,
          "0200 0201 0202 0300" },
        { "sei still takes a pending irq", 0x200, 0x20, 0xFF, 0, -1, -1, 16,
          "0200 0201 0300 0201" },
        { "plp to I=0 delays a pending irq", 0x200, 0x24, 0xFE, 0, -1, -1,
          16, "0200 0201 0202 0300" },
        { "plp to I=1 still takes a pending irq", 0x200, 0x20, 0xFE, 0, -1,
          -1, 16, "0200 0201 0300" },
        { "irq masked by I", 0x200, 0x24, 0xFF, 0, -1, -1, 8,
          "0200 0201 0202 0203" },
        { "taken branch, irq before the operand", 0x200, 0x20, 0xFF, 0, -1,
          -1, 14, "0200 0202 0300" },
        { "taken branch, irq during the operand", 0x200, 0x20, 0xFF, 1, -1,
          -1, 14, "0200 0202 0203 0300" },
        { "taken branch over a page, irq late", 0x2FD, 0x20, 0xFF, 2, -1,
          -1, 14, "02FD 0302 0300" },
        { "taken branch over a page, too late", 0x2FD, 0x20, 0xFF, 3, -1,
          -1, 14, "02FD 0302 0303 0300" },
        { "nmi held is taken once", 0x200, 0x24, 0xFF, -1, 0, -1, 40,
          "0200 0201 0400 0201 0202 0203 0204 0205 0206 0207 0208 0209 "
          "020A 020B 020C 020D" },
        { "nmi pulse is taken once", 0x200, 0x24, 0xFF, -1, 0, 3, 40,
          "0200 0201 0400 0201 0202 0203 0204 0205 0206 0207 0208 0209 "
          "020A 020B 020C 020D" },
    };
    unsigned m, i;

    for (m = 0; m < sizeof(k_models); m++)
    {
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
        {
            const case_t *c = &cases[i];

            setup();
            if (strstr(c->name, "cli") != NULL)
            {
                ram[0x200] = 0x58;
            }
            else if (strstr(c->name, "sei") != NULL)
            {
                ram[0x200] = 0x78;
            }
            else if (strstr(c->name, "plp to I=0") != NULL)
            {
                ram[0x200] = 0x28;
                ram[0x1FF] = 0x20;
            }
            else if (strstr(c->name, "plp to I=1") != NULL)
            {
                ram[0x200] = 0x28;
                ram[0x1FF] = 0x24;
            }
            else if (strstr(c->name, "branch over a page") != NULL)
            {
                ram[0x2FD] = 0xD0;
                ram[0x2FE] = 0x03;
            }
            else if (strstr(c->name, "taken branch") != NULL)
            {
                ram[0x200] = 0xD0;
                ram[0x201] = 0x00;
            }
            run_case(k_models[m], c);
        }
    }
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("irq timing ok\n");
    return 0;
}
