#include "bbc_addon.h"

#include <stdlib.h>
#include <string.h>

#define ALL_BBC (BBC_BOARD_ON_B | BBC_BOARD_ON_BPLUS | BBC_BOARD_ON_MASTER)
#define ANY (ALL_BBC | BBC_BOARD_ON_ELECTRON)
#define MASTER BBC_BOARD_ON_MASTER

/* Costs are thousands of instructions per field, from the QEMU perf
 * scenarios: each parasite's scenario over master-idle, and the synths over
 * mode7-idle (rounded up). The faster 65C02s scale the 3 MHz figure by clock.
 * A parasite's cost on core 0 when it runs on its own core, and the hard
 * disc's, are not measured. The AMX mouse is the extra work of running each
 * field in slices, measured as amx-idle over mode7-idle (rounded up). */
static const bbc_addon_t k_addons[] = {
    {"tube.65c02", "65C02 3 MHz", BBC_ADDON_TUBE, ANY, 10300, 1},
    {"tube.65c102", "65C102 4 MHz", BBC_ADDON_TUBE, MASTER, 13800, 1},
    {"tube.65c02_8", "65C02 8 MHz", BBC_ADDON_TUBE, ANY, 27700, 1},
    {"tube.z80", "Z80 6 MHz", BBC_ADDON_TUBE, ANY, 8900, 1},
    {"tube.80186", "80186 10 MHz", BBC_ADDON_TUBE, MASTER, 8400, 2},
    {"tube.6809", "6809 2 MHz", BBC_ADDON_TUBE, ANY, 3400, 1},
    {"tube.arm2", "ARM2 8 MHz", BBC_ADDON_TUBE, ANY, 15900, 8},
    {"bus.jim_ram", "JIM RAM", BBC_ADDON_BUS, ANY, 0, 16},
    {"bus.harddisc", "Hard disc", BBC_ADDON_BUS, ANY, 0, 1},
    {"bus.music5000", "Music 5000", BBC_ADDON_SYNTH, ANY, 500, 1},
    {"bus.beebsid", "BeebSID", BBC_ADDON_SYNTH, ANY, 500, 1},
    {"port.amx", "AMX mouse", BBC_ADDON_PORT, ALL_BBC, 270, 0},
};

#define COUNT ((int)(sizeof(k_addons) / sizeof(k_addons[0])))

int bbc_addon_count(void)
{
    return COUNT;
}

const bbc_addon_t *bbc_addon_at(int index)
{
    return index >= 0 && index < COUNT ? &k_addons[index] : NULL;
}

const bbc_addon_t *bbc_addon_find(const char *id)
{
    for (int i = 0; i < COUNT; i++)
    {
        if (strcmp(k_addons[i].id, id) == 0)
        {
            return &k_addons[i];
        }
    }
    return NULL;
}

void bbc_addon_tube_parts(const bbc_addon_t *addon, char *cpu, unsigned size,
                          unsigned *mhz)
{
    const char *id = addon->id + 5; /* after "tube." */
    const char *under = strchr(id, '_');
    size_t n = under != NULL ? (size_t)(under - id) : strlen(id);

    if (size > 0u)
    {
        if (n >= size)
        {
            n = size - 1u;
        }
        memcpy(cpu, id, n);
        cpu[n] = '\0';
    }
    *mhz = under != NULL ? (unsigned)atoi(under + 1) : 0u;
}

const bbc_addon_t *bbc_addon_tube_find(const char *cpu, unsigned mhz)
{
    for (int i = 0; i < COUNT; i++)
    {
        char id[16];
        unsigned clock;

        if (k_addons[i].kind != BBC_ADDON_TUBE)
        {
            continue;
        }
        bbc_addon_tube_parts(&k_addons[i], id, sizeof(id), &clock);
        if (strcmp(id, cpu) == 0 && clock == mhz)
        {
            return &k_addons[i];
        }
    }
    return NULL;
}

int bbc_addon_tube_known(const char *cpu)
{
    for (int i = 0; i < COUNT; i++)
    {
        char id[16];
        unsigned clock;

        if (k_addons[i].kind == BBC_ADDON_TUBE)
        {
            bbc_addon_tube_parts(&k_addons[i], id, sizeof(id), &clock);
            if (strcmp(id, cpu) == 0)
            {
                return 1;
            }
        }
    }
    return 0;
}

/* Add-on costs are instruction counts from QEMU, not measured on a board, so
 * they keep the wider margin the display options had before they were. */
#define ADDON_MARGIN_X10 13u

static int fits_core(const bbc_host_t *host, unsigned load_k, unsigned add_k)
{
    return load_k + add_k * ADDON_MARGIN_X10 / 10u <= host->budget_k;
}

bbc_addon_fit_t bbc_addon_fits(const bbc_host_t *host,
                               const bbc_addon_set_t *set,
                               const bbc_addon_t *addon, int *core)
{
    unsigned load = bbc_cost_base_k(set->model) + set->core0_extra_k;
    int own = addon->kind == BBC_ADDON_TUBE   ? set->own_core
              : addon->kind == BBC_ADDON_PORT ? 0
                                              : set->render_core;
    int spare;

    if (core != NULL)
    {
        *core = 0;
    }
    if ((addon->models & bbc_board_model_bit(set->model)) == 0u)
    {
        return BBC_ADDON_NOT_FOR_MODEL;
    }
    if (set->model == BBC_MODEL_ELECTRON && !set->ap5)
    {
        return BBC_ADDON_NEEDS_AP5;
    }
    if (addon->kind == BBC_ADDON_TUBE && set->tube_taken)
    {
        return BBC_ADDON_TUBE_TAKEN;
    }
    if (addon->ram_mb > set->ram_mb)
    {
        return BBC_ADDON_NO_RAM;
    }
    /* A machine that cannot hold 50 Hz alone is given nothing more. */
    if (load > host->budget_k)
    {
        return BBC_ADDON_NO_CORE;
    }
    /* A second core holds only the add-on, so its whole budget is free. A
     * parasite takes one whenever it can: beside the host it costs core 0
     * several ms a field, on its own core under 2 ms. A synth stays on
     * core 0 while it fits there. */
    spare = own && fits_core(host, 0u, addon->cost_k);
    if (addon->cost_k == 0u ||
        (!(spare && addon->kind == BBC_ADDON_TUBE) &&
         fits_core(host, load, addon->cost_k)))
    {
        return BBC_ADDON_FITS;
    }
    if (spare)
    {
        if (core != NULL)
        {
            *core = addon->kind == BBC_ADDON_TUBE ? 1 : 2;
        }
        return BBC_ADDON_FITS;
    }
    return BBC_ADDON_NO_CORE;
}

void bbc_addon_left_out(const bbc_host_t *host, const bbc_addon_set_t *set,
                        char *out, unsigned size)
{
    unsigned n = 0;

    if (size == 0u)
    {
        return;
    }
    out[0] = '\0';
    for (int i = 0; i < COUNT; i++)
    {
        const bbc_addon_t *a = &k_addons[i];
        bbc_addon_fit_t f = bbc_addon_fits(host, set, a, NULL);

        if (a->kind != BBC_ADDON_PORT &&
            (f == BBC_ADDON_NO_CORE || f == BBC_ADDON_NO_RAM))
        {
            size_t len = strlen(a->title);

            if (n + len + 3u >= size)
            {
                break;
            }
            if (n != 0u)
            {
                out[n++] = ',';
                out[n++] = ' ';
            }
            memcpy(out + n, a->title, len + 1u);
            n += (unsigned)len;
        }
    }
}
