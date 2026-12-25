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
