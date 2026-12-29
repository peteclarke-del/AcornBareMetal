#include "bbc_compat.h"

#include "format.h"
#include <string.h>

#include "bbc_board.h"

#define B BBC_BOARD_ON_B
#define BP BBC_BOARD_ON_BPLUS
#define MA BBC_BOARD_ON_MASTER
#define EL BBC_BOARD_ON_ELECTRON
#define ALL (B | BP | MA | EL)

typedef struct
{
    const char *id;
    const char *title;
    unsigned models;
    bbc_conn_t conn;
    uint32_t needs;        /* items that must be fitted */
    unsigned needs_models; /* machines the need applies on */
    uint32_t clashes;      /* items it cannot share a machine with */
    unsigned needs_slot;   /* machines where it plugs into a cartridge slot */
} item_t;

#define BIT BBC_ITEM_BIT

/* Items that provide a cartridge slot on the Electron. */
static const uint32_t k_slot_providers = BIT(BBC_ITEM_PLUS1);

/* The Plus 3 passes the expansion edge through, so a card that shares
 * nothing with it can sit behind it. The Ramtop cards plug straight into the
 * edge and pass nothing on, so no other edge device goes with them, except
 * the Plus 3 in front of the ElkSD64. The ElkSD64 answers at &FC71 and &FC72,
 * which are the Plus 1's printer and status; the ElkSD128 also answers the
 * joystick ports at &FC70 and &FCC0. The First Byte interface and the Plus 3
 * both use &FCC0. */
static const item_t k_items[BBC_ITEM_COUNT] = {
    [BBC_ITEM_PLUS1] = {"plus1", "Plus 1", EL, BBC_CONN_EDGE, 0, 0,
                        BIT(BBC_ITEM_ELKSD64) | BIT(BBC_ITEM_ELKSD128)},
    [BBC_ITEM_PLUS3] = {"plus3", "Plus 3", EL, BBC_CONN_EDGE, 0, 0,
                        BIT(BBC_ITEM_FIRSTBYTE) | BIT(BBC_ITEM_ELKSD128)},
    [BBC_ITEM_AP5] = {"ap5", "AP5", EL, BBC_CONN_EDGE, 0, 0,
                      BIT(BBC_ITEM_ELKSD64) | BIT(BBC_ITEM_ELKSD128), EL},
    [BBC_ITEM_FIRSTBYTE] = {"firstbyte", "First Byte interface", EL,
                            BBC_CONN_EDGE, 0, 0, BIT(BBC_ITEM_ELKSD128)},
    [BBC_ITEM_ELKSD64] = {"elksd64", "Ramtop ElkSD64", EL, BBC_CONN_EDGE, 0, 0,
                          BIT(BBC_ITEM_ELKSD128) | BIT(BBC_ITEM_AP5) |
                              BIT(BBC_ITEM_FIRSTBYTE)},
    [BBC_ITEM_ELKSD128] = {"elksd128", "Ramtop ElkSD128", EL, BBC_CONN_EDGE, 0,
                           0, BIT(BBC_ITEM_AP5)},
    [BBC_ITEM_SLOGGER] = {"slogger", "Slogger Master RAM Board", EL,
                          BBC_CONN_INTERNAL, 0, 0, BIT(BBC_ITEM_OSTC)},
    [BBC_ITEM_OSTC] = {"ostc", "OSTC board", EL, BBC_CONN_INTERNAL, 0, 0, 0},
    [BBC_ITEM_ROMCART] = {"romcart", "ROM cartridge", MA | EL, BBC_CONN_CART,
                          BIT(BBC_ITEM_PLUS1), EL, 0},
    [BBC_ITEM_EMRAM32] = {"emram32", "Ramtop EMRAM32", MA | EL, BBC_CONN_CART,
                          BIT(BBC_ITEM_PLUS1), EL, 0},
    [BBC_ITEM_JRAM] = {"jram", "ARA III Just RAM", MA | EL, BBC_CONN_CART,
                       BIT(BBC_ITEM_PLUS1), EL, 0},
    [BBC_ITEM_ABR] = {"abr", "Retro Hardware ABR", MA | EL, BBC_CONN_CART,
                      BIT(BBC_ITEM_PLUS1), EL, 0},
    [BBC_ITEM_AQR] = {"aqr", "P.R.E.S. AQR", MA | EL, BBC_CONN_CART,
                      BIT(BBC_ITEM_PLUS1), EL, 0},
    [BBC_ITEM_ELKSDP1] = {"elksdp1", "Ramtop ElkSD Plus 1", EL, BBC_CONN_CART,
                          BIT(BBC_ITEM_PLUS1), EL, 0},
    [BBC_ITEM_MASTERSD] = {"mastersd", "Ramtop MasterSD (R2)", MA,
                           BBC_CONN_CART, 0, 0, 0},
    [BBC_ITEM_TUBE] = {"tube", "Tube coprocessor", ALL, BBC_CONN_AP5,
                       BIT(BBC_ITEM_AP5), EL, 0},
    [BBC_ITEM_JIM] = {"jim", "JIM RAM", ALL, BBC_CONN_AP5, BIT(BBC_ITEM_AP5),
                      EL, 0},
    [BBC_ITEM_MUSIC5000] = {"music5000", "Music 5000", ALL, BBC_CONN_AP5,
                            BIT(BBC_ITEM_AP5), EL, 0},
    [BBC_ITEM_BEEBSID] = {"beebsid", "BeebSID", ALL, BBC_CONN_AP5,
                          BIT(BBC_ITEM_AP5), EL, 0},
    [BBC_ITEM_HDISC] = {"hdisc", "Hard disc adapter", ALL, BBC_CONN_AP5,
                        BIT(BBC_ITEM_AP5), EL, 0},
    [BBC_ITEM_AMX] = {"amx", "AMX mouse", B | BP | MA, BBC_CONN_USERPORT, 0, 0,
                      0}};

/* How a reason names an item, where the title is too long for a menu row. */
static const char *const k_names[BBC_ITEM_COUNT] = {
    [BBC_ITEM_FIRSTBYTE] = "First Byte",
    [BBC_ITEM_ELKSD64] = "ElkSD64",
    [BBC_ITEM_ELKSD128] = "ElkSD128"};

static const char *item_name(bbc_item_t item)
{
    return k_names[item] != NULL ? k_names[item] : k_items[item].title;
}

/* Cartridges that fit one socket only once. */
static const uint32_t k_single = BIT(BBC_ITEM_ELKSDP1) |
                                 BIT(BBC_ITEM_MASTERSD);

const char *bbc_item_id(bbc_item_t item)
{
    return item < BBC_ITEM_COUNT ? k_items[item].id : "";
}

const char *bbc_item_title(bbc_item_t item)
{
    return item < BBC_ITEM_COUNT ? k_items[item].title : "";
}

bbc_conn_t bbc_item_conn(bbc_item_t item)
{
    return k_items[item].conn;
}

bbc_item_t bbc_item_find(const char *id)
{
    for (int i = 0; i < BBC_ITEM_COUNT; i++)
    {
        if (strcmp(k_items[i].id, id) == 0)
        {
            return (bbc_item_t)i;
        }
    }
    return BBC_ITEM_COUNT;
}

static bbc_compat_result_t refuse(bbc_compat_why_t *why,
                                  bbc_compat_result_t r, bbc_item_t other)
{
    if (why != NULL)
    {
        why->result = r;
        why->other = other;
    }
    return r;
}

static int shares(bbc_item_t a, bbc_item_t b)
{
    return (k_items[a].clashes & BIT(b)) != 0u ||
           (k_items[b].clashes & BIT(a)) != 0u;
}

/* The first item of mask, or BBC_ITEM_COUNT. */
static bbc_item_t first_of(uint32_t mask)
{
    for (int i = 0; i < BBC_ITEM_COUNT; i++)
    {
        if ((mask & BIT(i)) != 0u)
        {
            return (bbc_item_t)i;
        }
    }
    return BBC_ITEM_COUNT;
}

bbc_compat_result_t bbc_compat_check(bbc_model_t model,
                                     const bbc_compat_set_t *have,
                                     bbc_item_t add, bbc_compat_why_t *why)
{
    const item_t *it = &k_items[add];
    unsigned bit = bbc_board_model_bit(model);

    if ((it->models & bit) == 0u)
    {
        return refuse(why, BBC_COMPAT_NOT_FOR_MODEL, add);
    }
    if ((it->needs_models & bit) != 0u && (have->items & it->needs) != it->needs)
    {
        return refuse(why, BBC_COMPAT_NEEDS,
                      first_of(it->needs & ~have->items));
    }
    if ((have->items & BIT(add)) != 0u &&
        (it->conn != BBC_CONN_CART || (k_single & BIT(add)) != 0u))
    {
        return refuse(why, BBC_COMPAT_ALREADY, add);
    }
    if ((it->needs_slot & bit) != 0u && (have->items & k_slot_providers) == 0u)
    {
        return refuse(why, BBC_COMPAT_NEEDS_SLOT, first_of(k_slot_providers));
    }
    for (int i = 0; i < BBC_ITEM_COUNT; i++)
    {
        if ((have->items & BIT(i)) != 0u && shares(add, (bbc_item_t)i))
        {
            return refuse(why, BBC_COMPAT_CLASH, (bbc_item_t)i);
        }
    }
    if (it->conn == BBC_CONN_CART && have->carts >= BBC_COMPAT_SOCKETS_MAX)
    {
        return refuse(why, BBC_COMPAT_SOCKETS, add);
    }
    return refuse(why, BBC_COMPAT_OK, add);
}

bbc_compat_result_t bbc_compat_check_remove(bbc_model_t model,
                                            const bbc_compat_set_t *have,
                                            bbc_item_t item,
                                            bbc_compat_why_t *why)
{
    unsigned bit = bbc_board_model_bit(model);

    for (int i = 0; i < BBC_ITEM_COUNT; i++)
    {
        if (i != (int)item && (have->items & BIT(i)) != 0u &&
            (k_items[i].needs & BIT(item)) != 0u &&
            (k_items[i].needs_models & bit) != 0u)
        {
            return refuse(why, BBC_COMPAT_NEEDED_BY, (bbc_item_t)i);
        }
    }
    if ((k_slot_providers & BIT(item)) != 0u &&
        (have->items & k_slot_providers & ~BIT(item)) == 0u)
    {
        for (int i = 0; i < BBC_ITEM_COUNT; i++)
        {
            if ((have->items & BIT(i)) != 0u && (k_items[i].needs_slot & bit) != 0u)
            {
                return refuse(why, BBC_COMPAT_NEEDED_BY, (bbc_item_t)i);
            }
        }
    }
    return refuse(why, BBC_COMPAT_OK, item);
}

void bbc_compat_text(const bbc_compat_why_t *why, bbc_item_t item, char *buf,
                     size_t size)
{
    const char *other = item_name(why->other);

    switch (why->result)
    {
    case BBC_COMPAT_NOT_FOR_MODEL:
        (void)bbc_snprintf(buf, size, "not for this machine");
        break;
    case BBC_COMPAT_NEEDS:
        (void)bbc_snprintf(buf, size, "needs the %s", other);
        break;
    case BBC_COMPAT_NEEDS_SLOT:
        (void)bbc_snprintf(buf, size, "needs a cartridge slot");
        break;
    case BBC_COMPAT_CLASH:
        (void)bbc_snprintf(buf, size,
                 k_items[item].conn == BBC_CONN_EDGE &&
                         k_items[why->other].conn == BBC_CONN_EDGE
                     ? "uses the expansion edge: remove the %s"
                 : k_items[item].conn == BBC_CONN_INTERNAL
                     ? "one board at a time: remove the %s"
                     : "cannot be used with the %s",
                 other);
        break;
    case BBC_COMPAT_ALREADY:
        (void)bbc_snprintf(buf, size, "already fitted");
        break;
    case BBC_COMPAT_SOCKETS:
        (void)bbc_snprintf(buf, size, "both sockets are in use");
        break;
    case BBC_COMPAT_NEEDED_BY:
        (void)bbc_snprintf(buf, size, "remove the %s first", other);
        break;
    default:
        if (size > 0u)
        {
            buf[0] = '\0';
        }
        break;
    }
}
