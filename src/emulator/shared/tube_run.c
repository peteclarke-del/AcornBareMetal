#include "tube_run.h"

#include <stdlib.h>

tube_t *tube_create(const tube_cpu_def_t *def, const tube_cpu_cfg_t *cfg, int mode)
{
    tube_t *t;

    if (def == NULL)
        return NULL;
    t = (tube_t *)calloc(1, sizeof *t);
    if (t == NULL)
        return NULL;
    tube_ula_init(&t->ula);
    t->def = def;
    t->mode = mode;
    t->cpu = def->create(&t->ula, cfg);
    if (t->cpu == NULL) {
        free(t);
        return NULL;
    }
    return t;
}

void tube_destroy(tube_t *t)
{
    if (t == NULL)
        return;
    t->cpu->ops->destroy(t->cpu);
    free(t);
}

void tube_reset(tube_t *t)
{
    tube_ula_reset(&t->ula);
    t->cpu->ops->reset(t->cpu);
    t->frac = 0;
}

void tube_rebase(tube_t *t, uint64_t now)
{
    t->host_cycles = now;
    t->frac = 0;
}

int tube_load_rom(tube_t *t, const uint8_t *data, size_t size)
{
    return t->cpu->ops->load_rom(t->cpu, data, size);
}

void tube_run_to(tube_t *t, uint64_t now)
{
    uint64_t n;

    if (now <= t->host_cycles)
        return;
    t->frac += (now - t->host_cycles) * t->cpu->clock_hz;
    t->host_cycles = now;
    n = t->frac / TUBE_HOST_HZ;
    t->frac -= n * TUBE_HOST_HZ;
    while (n) {
        uint32_t slice = n > 0x10000u ? 0x10000u : (uint32_t)n;

        t->para_cycles += t->cpu->ops->run(t->cpu, slice);
        n -= slice;
    }
}

uint8_t tube_host_read(tube_t *t, unsigned reg, uint64_t now, int effects)
{
    tube_run_to(t, now);
    return tube_ula_host_read(&t->ula, reg, effects);
}

void tube_host_write(tube_t *t, unsigned reg, uint8_t value, uint64_t now)
{
    tube_run_to(t, now);
    tube_ula_host_write(&t->ula, reg, value);
}

int tube_irq(tube_t *t, uint64_t now)
{
    tube_run_to(t, now);
    return tube_ula_host_irq(&t->ula);
}
