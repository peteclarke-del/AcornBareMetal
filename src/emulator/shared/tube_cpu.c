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
 * operands of &FEE5 become &FCE5. The same bytes are valid Z80 and x86 code,
 * so only the two ROMs checked by hand are patched: the version of each
 * client that the scenarios boot, known by a hash of its image. */
static const struct
{
    const char *cpu;
    size_t size;
    uint32_t hash;
    unsigned sites;     /* operands the patch rewrites */
} k_known[] = {
    {"z80", 4096, 0x9da2e659u, 2},
    {"80186", 16384, 0xa5e9eadfu, 8},
};

static uint32_t fnv1a(const uint8_t *p, size_t n)
{
    uint32_t h = 0x811c9dc5u;

    while (n--)
        h = (h ^ *p++) * 0x01000193u;
    return h;
}

int tube_cpu_patch_for_electron(const tube_cpu_def_t *def, uint8_t *rom,
                                size_t size)
{
    unsigned sites = 0;
    int known = -1;

    if (def == NULL)
        return -1;
    if (strcmp(def->id, "z80") != 0 && strcmp(def->id, "80186") != 0)
        return 0;
    for (unsigned i = 0; i < sizeof k_known / sizeof k_known[0]; i++)
        if (strcmp(def->id, k_known[i].cpu) == 0 && size == k_known[i].size &&
            fnv1a(rom, size) == k_known[i].hash)
            known = (int)i;
    if (known < 0)
        return -1;
    for (size_t i = 1; i + 2 < size; i++) {
        uint8_t op = rom[i - 1];

        if (rom[i] == 0xE5 && rom[i + 1] == 0xFE &&
            (op == 0xAD || op == 0x8D || op == 0x2C || op == 0xAE ||
             op == 0x8E)) {
            rom[i + 1] = 0xFC;
            sites++;
        }
    }
    return sites == k_known[known].sites ? 0 : -1;
}
