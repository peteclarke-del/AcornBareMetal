#ifndef BBC_COMPAT_H
#define BBC_COMPAT_H

/* What may be fitted together. One table says, for every board, cartridge
 * and add-on, where it plugs in, which machines have it, what it needs and
 * what it cannot share a machine with. The menu, the settings loader and the
 * control port all ask bbc_compat_check, so a greyed row, a refused setting
 * and a dropped item give the same words. */

#include <stddef.h>
#include <stdint.h>

#include "bbc_machine.h"

typedef enum
{
    BBC_ITEM_PLUS1,
    BBC_ITEM_PLUS3,
    BBC_ITEM_AP5,
    BBC_ITEM_FIRSTBYTE,
    BBC_ITEM_ELKSD64,
    BBC_ITEM_ELKSD128,
    BBC_ITEM_SLOGGER,
    BBC_ITEM_OSTC,
    BBC_ITEM_ROMCART,
    BBC_ITEM_EMRAM32,
    BBC_ITEM_JRAM,
    BBC_ITEM_ABR,
    BBC_ITEM_AQR,
    BBC_ITEM_ELKSDP1,
    BBC_ITEM_MASTERSD,
    BBC_ITEM_TUBE,
    BBC_ITEM_JIM,
    BBC_ITEM_MUSIC5000,
    BBC_ITEM_BEEBSID,
    BBC_ITEM_HDISC,
    BBC_ITEM_AMX,
    BBC_ITEM_COUNT
} bbc_item_t;

/* Where an item plugs in. */
typedef enum
{
    BBC_CONN_INTERNAL, /* inside the case */
    BBC_CONN_EDGE,     /* the Electron's rear expansion edge */
    BBC_CONN_CART,     /* a cartridge socket: the Plus 1's, or the Master's */
    BBC_CONN_AP5,      /* a port the AP5 provides */
    BBC_CONN_BUS,      /* the BBC's 1 MHz bus and Tube connectors */
    BBC_CONN_USERPORT  /* the BBC's user port */
} bbc_conn_t;

typedef enum
{
    BBC_COMPAT_OK = 0,
    BBC_COMPAT_NOT_FOR_MODEL,
    BBC_COMPAT_NEEDS,      /* another item must be fitted first */
    BBC_COMPAT_NEEDS_SLOT, /* it plugs into a cartridge slot and none is fitted */
    BBC_COMPAT_CLASH,      /* shares the connector or an address with another */
    BBC_COMPAT_ALREADY,    /* fitted */
    BBC_COMPAT_SOCKETS,    /* both cartridge sockets are in use */
    BBC_COMPAT_NEEDED_BY   /* removing it would strand another item */
} bbc_compat_result_t;

#define BBC_COMPAT_SOCKETS_MAX 2

/* What a machine has fitted: a bit for each item, and how many cartridge
 * sockets are in use (the same cartridge may fill both). */
typedef struct
{
    uint32_t items;
    int carts;
} bbc_compat_set_t;

/* Why an item cannot be added or removed: the result and the item in the
 * way, or the one it needs. */
typedef struct
{
    bbc_compat_result_t result;
    bbc_item_t other;
} bbc_compat_why_t;

#define BBC_ITEM_BIT(i) (1u << (unsigned)(i))

const char *bbc_item_id(bbc_item_t item);
const char *bbc_item_title(bbc_item_t item);
bbc_conn_t bbc_item_conn(bbc_item_t item);
/* The item with this id, or BBC_ITEM_COUNT. */
bbc_item_t bbc_item_find(const char *id);

/* Whether the item may be added to the set on this machine. */
bbc_compat_result_t bbc_compat_check(bbc_model_t model,
                                     const bbc_compat_set_t *have,
                                     bbc_item_t add, bbc_compat_why_t *why);

/* Whether the item may be taken out: not while another item needs it. */
bbc_compat_result_t bbc_compat_check_remove(bbc_model_t model,
                                            const bbc_compat_set_t *have,
                                            bbc_item_t item,
                                            bbc_compat_why_t *why);

/* The reason in words for a menu row or a control reply: "needs the Plus 1",
 * "uses the expansion edge: remove the Plus 1". Empty for BBC_COMPAT_OK. */
void bbc_compat_text(const bbc_compat_why_t *why, bbc_item_t item, char *buf,
                     size_t size);

#endif
