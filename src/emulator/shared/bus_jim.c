#include "bus_jim.h"

#include <stdlib.h>

struct bus_jim
{
    unsigned mb;
    size_t size;
    unsigned char *ram;
};

__attribute__((weak)) void *bbc_platform_alloc_big(size_t size)
{
    return calloc(1, size);
}

__attribute__((weak)) void bbc_platform_free_big(void *p)
{
    free(p);
}

bus_jim_t *bus_jim_create(unsigned mb)
{
    bus_jim_t *j;

    if (mb < 1u || mb > BUS_JIM_MAX_MB)
    {
        return NULL;
    }
    j = (bus_jim_t *)calloc(1, sizeof *j);
    if (j == NULL)
    {
        return NULL;
    }
    j->mb = mb;
    j->size = (size_t)mb << 20;
    j->ram = (unsigned char *)bbc_platform_alloc_big(j->size);
    if (j->ram == NULL)
    {
        free(j);
        return NULL;
    }
    return j;
}

static void jim_destroy(void *ctx);

void bus_jim_destroy(bus_jim_t *j)
{
    if (j != NULL)
    {
        bbc_platform_free_big(j->ram);
        free(j);
    }
}

unsigned bus_jim_size_mb(const bus_jim_t *j)
{
    return j->mb;
}

static uint8_t jim_read(void *ctx, unsigned addr, uint64_t now, int effects)
{
    const bus_jim_t *j = (const bus_jim_t *)ctx;

    (void)now;
    (void)effects;
    return j->ram[addr & 0xFFFFFFu];
}

static void jim_write(void *ctx, unsigned addr, uint8_t value, uint64_t now)
{
    bus_jim_t *j = (bus_jim_t *)ctx;

    (void)now;
    j->ram[addr & 0xFFFFFFu] = value;
}

void bus_jim_device(bus_jim_t *j, bus1m_device_t *out)
{
    *out = (bus1m_device_t){0};
    out->id = "jim_ram";
    out->jim = 1;
    out->jim_lo = 0;
    out->jim_hi = (unsigned)(j->size >> 8) - 1u;
    out->read = jim_read;
    out->write = jim_write;
    out->destroy = jim_destroy;
    out->ctx = j;
}

static void jim_destroy(void *ctx)
{
    bus_jim_destroy((bus_jim_t *)ctx);
}
