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
        step_cpu(m, 0, 1, 1);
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

int main(void)
{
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
