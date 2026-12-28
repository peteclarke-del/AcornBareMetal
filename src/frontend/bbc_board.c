#include "bbc_board.h"

#include <string.h>

#include "format.h"

#define B BBC_BOARD_ON_B
#define BP BBC_BOARD_ON_BPLUS
#define MA BBC_BOARD_ON_MASTER
#define EL BBC_BOARD_ON_ELECTRON

/* Boards for the B+ must supply whole pairs of banks, as its ROM sockets
 * take 32K. */
static const bbc_board_t k_boards[] = {
    {"swr16", "Solidisk SWR 16K", B, BBC_BOARD_BANKS, 0x8000u, 0, 0},
    {"swr32", "Solidisk SWR 32K", B | BP, BBC_BOARD_BANKS, 0xC000u, 0, 0},
    {"swr64", "Solidisk SWR 64K", B | BP, BBC_BOARD_BANKS, 0xF000u, 0, 0},
    {"swr128", "Solidisk SWR 128K", B | BP, BBC_BOARD_BANKS, 0xFF00u, 0, 0},
    {"ramamp", "Ramamp", B, BBC_BOARD_BANKS, 0x2400u, 0, 1},
    {"atpl", "ATPL Sidewise", B, BBC_BOARD_BANKS, 0x8000u, 0x8000u, 1},
    {"we12rom", "Watford 12 ROM board", B, BBC_BOARD_BANKS, 0x4000u, 0x4000u,
     1},
    {"we13rom", "Watford 13 ROM board", B, BBC_BOARD_BANKS, 0x8000u, 0x8000u,
     1},
    {"weromram", "Watford ROM/RAM board", B, BBC_BOARD_BANKS, 0x40FFu,
     0x4000u, 1},
    {"mr3000", "Peartree MR3000", B, BBC_BOARD_BANKS, 0xA000u, 0, 1},
    {"mr4200", "Peartree MR4200", B | BP, BBC_BOARD_BANKS, 0xC000u, 0, 1},
    {"mr4300", "Peartree MR4300", B | BP, BBC_BOARD_BANKS, 0xFF00u, 0xFF00u,
     1},
    {"we32kram", "Watford 32K RAM card", B, BBC_BOARD_MAIN_RAM, 0, 0, 0},
    {"ariesb20", "Aries B20", B, BBC_BOARD_MAIN_RAM, 0, 0, 0},
    {"memexb20", "Memex B20", B, BBC_BOARD_MAIN_RAM, 0, 0, 0},
    {"raven20", "Raven-20", B, BBC_BOARD_MAIN_RAM, 0, 0, 0},
    {"romcart", "ROM cartridge", MA | EL, BBC_BOARD_CART, 0, 0, 0},
    {"emram32", "Ramtop EMRAM32", MA | EL, BBC_BOARD_CART, 0x3u, 0, 0},
    {"jram", "ARA III Just RAM", MA | EL, BBC_BOARD_CART, 0x3u, 0, 0},
    {"abr", "Retro Hardware ABR", MA | EL, BBC_BOARD_CART, 0x3u, 0x3u, 1},
    {"aqr", "P.R.E.S. AQR", MA | EL, BBC_BOARD_CART, 0x3u, 0x3u, 1},
    {"elksd64", "Ramtop ElkSD64", EL, BBC_BOARD_EDGE, 0x3000u, 0, 0},
    {"elksd128", "Ramtop ElkSD128", EL, BBC_BOARD_EDGE, 0x00FFu, 0, 0},
    {"elksdp1", "Ramtop ElkSD Plus 1", EL, BBC_BOARD_CART, 0x3u, 0, 0},
    {"mastersd", "Ramtop MasterSD (R2)", MA, BBC_BOARD_CART, 0x1u, 0, 0}};

int bbc_board_count(void)
{
    return (int)(sizeof(k_boards) / sizeof(k_boards[0]));
}

const bbc_board_t *bbc_board_at(int index)
{
    return index >= 0 && index < bbc_board_count() ? &k_boards[index] : NULL;
}

const bbc_board_t *bbc_board_find(const char *id)
{
    for (int i = 0; i < bbc_board_count(); i++)
    {
        if (strcmp(k_boards[i].id, id) == 0)
        {
            return &k_boards[i];
        }
    }
    return NULL;
}

unsigned bbc_board_model_bit(bbc_model_t model)
{
    return model == BBC_MODEL_B          ? BBC_BOARD_ON_B
           : model == BBC_MODEL_BPLUS    ? BBC_BOARD_ON_BPLUS
           : model == BBC_MODEL_ELECTRON ? BBC_BOARD_ON_ELECTRON
                                         : BBC_BOARD_ON_MASTER;
}

uint16_t bbc_board_ram_banks(const bbc_board_t *b, bbc_model_t model,
                             int cart_socket)
{
    int shift;

    if (b->kind != BBC_BOARD_CART)
    {
        return b->ram;
    }
    /* The Electron's front socket is banks 2,3; the Master's slot 1 is 0,1. */
    shift = (cart_socket == 0) == (model == BBC_MODEL_ELECTRON) ? 2 : 0;
    return (uint16_t)(b->ram << shift);
}

/* Banks of the main RAM option that are already RAM. */
static uint16_t main_ram_banks(const bbc_board_set_t *set)
{
    return set->model == BBC_MODEL_BPLUS && set->ram_kb == 128 ? 0x3003u : 0u;
}

/* The item-level rules for a board that is in the compatibility table. */
static bbc_board_fit_t fits_item(const bbc_board_set_t *set, bbc_item_t item,
                                 char *why, size_t size)
{
    bbc_compat_set_t have = {set->items, 0};
    bbc_compat_why_t reason;

    for (int i = 0; i < set->count; i++)
    {
        bbc_item_t f = bbc_item_find(set->ids[i]);

        if (f != BBC_ITEM_COUNT)
        {
            have.items |= BBC_ITEM_BIT(f);
            have.carts += bbc_item_conn(f) == BBC_CONN_CART;
        }
    }
    switch (bbc_compat_check(set->model, &have, item, &reason))
    {
    case BBC_COMPAT_OK:
        return BBC_BOARD_FITS;
    case BBC_COMPAT_NOT_FOR_MODEL:
        return BBC_BOARD_NOT_FOR_MODEL;
    case BBC_COMPAT_NEEDS:
    case BBC_COMPAT_NEEDS_SLOT:
        bbc_compat_text(&reason, item, why, size);
        return BBC_BOARD_NEEDS;
    case BBC_COMPAT_ALREADY:
        return BBC_BOARD_ALREADY;
    case BBC_COMPAT_SOCKETS:
        return BBC_BOARD_SOCKETS_FULL;
    default:
        bbc_compat_text(&reason, item, why, size);
        return BBC_BOARD_CLASH;
    }
}

bbc_board_fit_t bbc_board_fits_why(const bbc_board_set_t *set,
                                   const bbc_board_t *b, char *why,
                                   size_t size)
{
    uint16_t taken = main_ram_banks(set);
    bbc_item_t item = bbc_item_find(b->id);
    bbc_board_fit_t fit;
    char text[80] = "";

    if ((b->models & bbc_board_model_bit(set->model)) == 0u)
    {
        fit = BBC_BOARD_NOT_FOR_MODEL;
    }
    else if (item != BBC_ITEM_COUNT)
    {
        fit = fits_item(set, item, text, sizeof(text));
    }
    else
    {
        fit = BBC_BOARD_FITS;
        for (int i = 0; i < set->count && fit == BBC_BOARD_FITS; i++)
        {
            const bbc_board_t *f = bbc_board_find(set->ids[i]);

            if (f == NULL)
            {
                continue;
            }
            if (f == b)
            {
                fit = BBC_BOARD_ALREADY;
            }
            else if (f->kind == BBC_BOARD_MAIN_RAM &&
                     b->kind == BBC_BOARD_MAIN_RAM)
            {
                fit = BBC_BOARD_ONE_MAIN_RAM;
            }
            else if (f->kind == BBC_BOARD_BANKS)
            {
                taken |= f->ram;
            }
        }
        if (fit == BBC_BOARD_FITS && (taken & b->ram) != 0u)
        {
            fit = BBC_BOARD_BANK_TAKEN;
        }
    }
    if (why != NULL && size > 0u)
    {
        (void)bbc_snprintf(why, size, "%s",
                           text[0] != '\0' ? text : bbc_board_why(fit));
    }
    return fit;
}

bbc_board_fit_t bbc_board_fits(const bbc_board_set_t *set,
                               const bbc_board_t *b)
{
    return bbc_board_fits_why(set, b, NULL, 0u);
}

const char *bbc_board_why(bbc_board_fit_t fit)
{
    switch (fit)
    {
    case BBC_BOARD_FITS:
        return "";
    case BBC_BOARD_NOT_FOR_MODEL:
        return "not for this machine";
    case BBC_BOARD_NEEDS:
        return "needs another item";
    case BBC_BOARD_CLASH:
        return "cannot be used with a fitted item";
    case BBC_BOARD_BANK_TAKEN:
        return "its banks are already RAM";
    case BBC_BOARD_ALREADY:
        return "already fitted";
    case BBC_BOARD_ONE_MAIN_RAM:
        return "only one main RAM board";
    default:
        return "both sockets are in use";
    }
}
