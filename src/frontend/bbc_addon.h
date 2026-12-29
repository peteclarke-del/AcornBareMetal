#ifndef BBC_ADDON_H
#define BBC_ADDON_H

/* Second processors and 1 MHz bus devices, and which board can hold them.
 *
 * Costs are thousands of AArch64 instructions per 20 ms field, the unit of
 * bbc_host_t.budget_k and bbc_cost.h. An add-on is offered only when the
 * machine, the display options in force and the add-on still fit a core's
 * budget, with the margin of bbc_cost.h on the add-on's own figure. Add-ons
 * the board cannot hold are left out of the menu, with one line naming them. */

#include "bbc_board.h"
#include "bbc_cost.h"
#include "bbc_host.h"

typedef enum
{
    BBC_ADDON_TUBE,  /* a second processor; one at a time */
    BBC_ADDON_SYNTH, /* renders audio on the 1 MHz bus */
    BBC_ADDON_BUS,   /* costs next to nothing */
    BBC_ADDON_PORT   /* on the user port; runs on core 0 with the machine */
} bbc_addon_kind_t;

typedef struct
{
    const char *id;     /* "tube.65c02", "bus.music5000" */
    const char *title;
    bbc_addon_kind_t kind;
    unsigned models;    /* BBC_BOARD_ON_ mask */
    unsigned cost_k;    /* per field; 0 for a device that costs nothing */
    unsigned ram_mb;    /* memory it needs */
} bbc_addon_t;

/* What is fitted and what the board can do, for the fit rule. */
typedef struct
{
    bbc_model_t model;
    int ap5;                    /* Electron only */
    int tube_taken;             /* another second processor is fitted */
    unsigned core0_extra_k;     /* display options and add-ons already on core 0 */
    int own_core;               /* the parasite may run on its own core */
    int render_core;            /* synths may render on core 2 */
    unsigned ram_mb;            /* memory the host has free for add-ons */
} bbc_addon_set_t;

typedef enum
{
    BBC_ADDON_FITS = 0,
    BBC_ADDON_NOT_FOR_MODEL,
    BBC_ADDON_NEEDS_AP5,
    BBC_ADDON_TUBE_TAKEN,
    BBC_ADDON_NO_CORE,
    BBC_ADDON_NO_RAM
} bbc_addon_fit_t;

int bbc_addon_count(void);
const bbc_addon_t *bbc_addon_at(int index);
const bbc_addon_t *bbc_addon_find(const char *id);

/* Whether the add-on can be fitted. When it can, *core is the core it runs
 * on: 0, or 1 for a parasite in its own mode, or 2 for a synth. */
bbc_addon_fit_t bbc_addon_fits(const bbc_host_t *host,
                               const bbc_addon_set_t *set,
                               const bbc_addon_t *addon, int *core);

/* The catalogue entry for a second processor by CPU id ("65c02") and clock in
 * MHz (0 for the part's own clock), or NULL. */
const bbc_addon_t *bbc_addon_tube_find(const char *cpu, unsigned mhz);
/* Whether any catalogue entry is a second processor with this CPU id. */
int bbc_addon_tube_known(const char *cpu);
/* Split a second processor's entry into its CPU id and clock in MHz (0 when
 * the part runs at its own clock). */
void bbc_addon_tube_parts(const bbc_addon_t *addon, char *cpu, unsigned size,
                          unsigned *mhz);

/* The base load of a machine on core 0: the busiest BBC model or the
 * Electron. */
unsigned bbc_cost_base_k(bbc_model_t model);

/* The titles of the add-ons that are for this model but not offered,
 * "ARM2, 65C02 8 MHz"; empty when nothing was left out. */
void bbc_addon_left_out(const bbc_host_t *host, const bbc_addon_set_t *set,
                        char *out, unsigned size);

#endif
