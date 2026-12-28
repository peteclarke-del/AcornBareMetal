#include "../../../src/emulator/bbc/bbc_machine.c"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

#define PASSES 100u

/* Machine cycles from reset until the fetch at the end of a counted loop that
 * reads 'addr' each pass:
 *
 *   C000  LDX #PASSES
 *   C002  LDA addr      4 cycles at 2 MHz
 *   C005  DEX           2
 *   C006  BNE C002      3 taken
 *   C008  JMP C008
 */
static uint64_t loop_cycles(bbc_model_t model, uint16_t addr)
{
    static uint8_t rom[2u * BBC_MACHINE_ROM_SIZE];
    uint8_t *os = rom + BBC_MACHINE_ROM_SIZE;
    static const uint8_t code[] = { 0xA2, PASSES, 0xAD, 0, 0, 0xCA, 0xD0, 0xFA,
                                    0x4C, 0x08, 0xC0 };
    bbc_machine_t *m = bbc_machine_create();
    uint64_t cycles;

    memset(rom, 0xEA, sizeof(rom));
    memcpy(os, code, sizeof(code));
    os[3] = (uint8_t)addr;
    os[4] = (uint8_t)(addr >> 8);
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    bbc_machine_set_model(m, model);
    CHECK(bbc_machine_load_system_rom(m, rom, sizeof(rom)) == 0);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    while (m->tick.address != 0xC008u || !qe6502_is_fetch(m->tick))
    {
        step_cpu(m, 0, TICK_HARDWARE, IRQ_RESYNC);
        CHECK(m->cycles < 100000u);
        if (m->cycles >= 100000u)
        {
            break;
        }
    }
    cycles = m->cycles;
    free(m);
    return cycles;
}

static void test_model(bbc_model_t model, const char *name)
{
    uint64_t fast = loop_cycles(model, 0x0070);
    uint64_t via = loop_cycles(model, 0xFE4D);
    uint64_t bus = loop_cycles(model, 0xFD00);
    uint64_t fdc = loop_cycles(model, 0xFE80);

    printf("%s: fast %llu, via %llu, bus %llu, fdc %llu\n", name,
           (unsigned long long)fast, (unsigned long long)via,
           (unsigned long long)bus, (unsigned long long)fdc);
    /* A 1 MHz read costs one extra cycle once the loop has settled on the
     * 1 MHz edge, plus one more when the first pass starts off it. */
    CHECK(via - fast >= PASSES && via - fast <= PASSES + 1u);
    CHECK(bus - fast >= PASSES && bus - fast <= PASSES + 1u);
    CHECK(fdc == fast);
}

/* A free-running timer interrupt on the user VIA while the main loop reads a
 * 1 MHz device. run_cycles takes the IRQ line as the last cycle left it;
 * stepping with a resync every cycle must agree at every field boundary. */
static bbc_machine_t *irq_machine(void)
{
    static uint8_t rom[2u * BBC_MACHINE_ROM_SIZE];
    uint8_t *os = rom + BBC_MACHINE_ROM_SIZE;
    static const uint8_t code[] = {
        0x78, 0xA9, 0xC0, 0x8D, 0x6E, 0xFE, 0xA9, 0x40, 0x8D, 0x6B, 0xFE,
        0xA9, 0x37, 0x8D, 0x64, 0xFE, 0xA9, 0x00, 0x8D, 0x65, 0xFE, 0x58,
        0xAD, 0x4D, 0xFE, 0x4C, 0x16, 0xC0};
    static const uint8_t handler[] = {0x48, 0xAD, 0x64, 0xFE,
                                      0xE6, 0x70, 0x68, 0x40};
    bbc_machine_t *m = bbc_machine_create();

    memset(rom, 0xEA, sizeof(rom));
    memcpy(os, code, sizeof(code));
    memcpy(os + 0x100, handler, sizeof(handler));
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    os[0x3FFE] = 0x00;
    os[0x3FFF] = 0xC1;
    bbc_machine_set_model(m, BBC_MODEL_B);
    CHECK(bbc_machine_load_system_rom(m, rom, sizeof(rom)) == 0);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    return m;
}

static void test_irq_resync(void)
{
    bbc_machine_t *fast = irq_machine();
    bbc_machine_t *slow = irq_machine();

    for (int field = 0; field < 40; field++)
    {
        uint64_t chunk = 1000u + (uint64_t)field * 37u;

        bbc_machine_run_cycles(fast, chunk);
        for (uint64_t i = 0; i < chunk; i++)
        {
            step_cpu(slow, 0, TICK_HARDWARE, IRQ_RESYNC);
        }
        CHECK(fast->cycles == slow->cycles);
        CHECK(bbc_machine_pc(fast) == bbc_machine_pc(slow));
        CHECK(bbc_machine_s(fast) == bbc_machine_s(slow));
        CHECK(fast->base[0x70] == slow->base[0x70]);
    }
    CHECK(fast->base[0x70] > 50u);
    free(fast);
    free(slow);
}

int main(void)
{
    test_irq_resync();
    test_model(BBC_MODEL_B, "B");
    test_model(BBC_MODEL_BPLUS, "B+");
    test_model(BBC_MODEL_MASTER128, "Master");
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("bbc stretch ok\n");
    return 0;
}
