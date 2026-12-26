#include "bbc_board.h"

#include <string.h>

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

bbc_board_fit_t bbc_board_fits(const bbc_board_set_t *set,
                               const bbc_board_t *b)
{
    uint16_t taken = main_ram_banks(set);
    int carts = 0;

    if ((b->models & bbc_board_model_bit(set->model)) == 0u)
    {
        return BBC_BOARD_NOT_FOR_MODEL;
    }
    if (set->model == BBC_MODEL_ELECTRON)
    {
        if (b->kind == BBC_BOARD_CART && !set->plus1)
        {
            return BBC_BOARD_NEEDS_PLUS1;
        }
        if (b->kind == BBC_BOARD_EDGE && set->plus1)
        {
            return BBC_BOARD_NO_PLUS1;
        }
    }
    for (int i = 0; i < set->count; i++)
    {
        const bbc_board_t *f = bbc_board_find(set->ids[i]);

        if (f == NULL)
        {
            continue;
        }
        if (f == b && (b->kind != BBC_BOARD_CART ||
                       strcmp(b->id, "elksdp1") == 0 ||
                       strcmp(b->id, "mastersd") == 0))
        {
            return BBC_BOARD_ALREADY;
        }
        if (f->kind == BBC_BOARD_MAIN_RAM && b->kind == BBC_BOARD_MAIN_RAM)
        {
            return BBC_BOARD_ONE_MAIN_RAM;
        }
        if (f->kind == BBC_BOARD_EDGE && b->kind == BBC_BOARD_EDGE)
        {
            return BBC_BOARD_ALREADY;
        }
        if (f->kind == BBC_BOARD_CART)
        {
            carts++;
        }
        else if (f->kind == BBC_BOARD_BANKS || f->kind == BBC_BOARD_EDGE)
        {
            taken |= f->ram;
        }
    }
    if (b->kind == BBC_BOARD_CART)
    {
        return carts >= 2 ? BBC_BOARD_SOCKETS_FULL : BBC_BOARD_FITS;
    }
    return (taken & b->ram) != 0u ? BBC_BOARD_BANK_TAKEN : BBC_BOARD_FITS;
}

const char *bbc_board_why(bbc_board_fit_t fit)
{
    switch (fit)
    {
    case BBC_BOARD_FITS:
        return "";
    case BBC_BOARD_NOT_FOR_MODEL:
        return "not for this machine";
    case BBC_BOARD_NEEDS_PLUS1:
        return "needs the Plus 1";
    case BBC_BOARD_NO_PLUS1:
        return "cannot be used with the Plus 1";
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
