#include "tube_cpu.h"

#include <string.h>

static const tube_cpu_def_t *const defs[] = {
    &tube_def_65c02,
    &tube_def_65c102,
    &tube_def_z80,
    &tube_def_6809,
    &tube_def_80186,
    &tube_def_arm2,
};

unsigned tube_cpu_count(void)
{
    return (unsigned)(sizeof defs / sizeof defs[0]);
}

const tube_cpu_def_t *tube_cpu_at(unsigned index)
{
    return index < tube_cpu_count() ? defs[index] : NULL;
}

const tube_cpu_def_t *tube_cpu_find(const char *id)
{
    for (unsigned i = 0; id != NULL && i < tube_cpu_count(); i++)
        if (strcmp(defs[i]->id, id) == 0)
            return defs[i];
    return NULL;
}

/* The Z80 and 80186 client ROMs carry 6502 host code that reaches the Tube
 * data register at &FEE5. The Electron's Tube sits at &FCE0, so absolute
 * operands of &FEE5 become &FCE5. Only a load, store or BIT opcode in front of
 * the operand counts, so data that happens to hold the same bytes is left. */
void tube_cpu_patch_for_electron(const tube_cpu_def_t *def, uint8_t *rom,
                                 size_t size)
{
    if (def == NULL || (strcmp(def->id, "z80") != 0 &&
                        strcmp(def->id, "80186") != 0))
        return;
    for (size_t i = 1; i + 2 < size; i++) {
        uint8_t op = rom[i - 1];

        if (rom[i] == 0xE5 && rom[i + 1] == 0xFE &&
            (op == 0xAD || op == 0x8D || op == 0x2C || op == 0xAE ||
             op == 0x8E))
            rom[i + 1] = 0xFC;
    }
}
