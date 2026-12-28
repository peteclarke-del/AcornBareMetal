#ifndef BBC_BOARD_H
#define BBC_BOARD_H

/* Catalogue of RAM boards and cartridges, and the one rule for what may be
 * fitted to a machine. The menu offers only boards that fit, and the
 * configuration drops any that do not. */

#include <stddef.h>
#include <stdint.h>

#include "bbc_compat.h"
#include "bbc_machine.h"

#define BBC_BOARD_MAX 4

typedef enum
{
    BBC_BOARD_BANKS,    /* sideways RAM inside a Model B or B+ */
    BBC_BOARD_MAIN_RAM, /* RAM that replaces &3000-&7FFF */
    BBC_BOARD_CART,     /* a cartridge: two sideways banks, FRED and JIM */
    BBC_BOARD_EDGE      /* an Electron edge-connector device */
} bbc_board_kind_t;

/* Models, as a bit mask. */
#define BBC_BOARD_ON_B 0x01u
#define BBC_BOARD_ON_BPLUS 0x02u
#define BBC_BOARD_ON_MASTER 0x04u
#define BBC_BOARD_ON_ELECTRON 0x08u

typedef struct
{
    const char *id;
    const char *title;
    unsigned models;
    bbc_board_kind_t kind;
    /* Banks the board provides as RAM, and those that are battery backed.
     * For a cartridge these are relative to its socket: bit 0 and 1. */
    uint16_t ram;
    uint16_t nv;
    int has_wp; /* a write-protect link on its RAM banks */
} bbc_board_t;

typedef enum
{
    BBC_BOARD_FITS = 0,
    BBC_BOARD_NOT_FOR_MODEL,
    BBC_BOARD_NEEDS,  /* another item must be fitted: the Plus 1 */
    BBC_BOARD_CLASH,  /* shares a connector or an address with a fitted item */
    BBC_BOARD_BANK_TAKEN,
    BBC_BOARD_ALREADY,
    BBC_BOARD_ONE_MAIN_RAM,
    BBC_BOARD_SOCKETS_FULL
} bbc_board_fit_t;

/* What a machine has fitted, for the fit rule. ids lists boards and
 * cartridges. */
typedef struct
{
    bbc_model_t model;
    int ram_kb;
    uint32_t items; /* BBC_ITEM_ bits fitted besides ids: Plus 1, Plus 3 ... */
    const char *const *ids;
    int count;
} bbc_board_set_t;

/* The BBC_BOARD_ON_ bit for a model. */
unsigned bbc_board_model_bit(bbc_model_t model);

int bbc_board_count(void);
const bbc_board_t *bbc_board_at(int index);
const bbc_board_t *bbc_board_find(const char *id);

/* Banks a board supplies on a machine. cart_socket is 0 or 1 for a
 * cartridge: the Electron's front and rear sockets, the Master's slots 1 and
 * 2 (banks 2,3 and 0,1 on the Electron; 0,1 and 2,3 on the Master). */
uint16_t bbc_board_ram_banks(const bbc_board_t *b, bbc_model_t model,
                             int cart_socket);

/* BBC_BOARD_FITS if the board may be added to the machine described by set,
 * else the reason. */
bbc_board_fit_t bbc_board_fits(const bbc_board_set_t *set,
                               const bbc_board_t *b);
/* As bbc_board_fits, and writes the reason in words to why. */
bbc_board_fit_t bbc_board_fits_why(const bbc_board_set_t *set,
                                   const bbc_board_t *b, char *why,
                                   size_t size);
const char *bbc_board_why(bbc_board_fit_t fit);

#endif
