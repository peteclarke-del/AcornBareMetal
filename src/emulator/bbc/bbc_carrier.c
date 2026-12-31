#include "bbc_carrier.h"

#include "inflate.h"

#include <stdlib.h>
#include <string.h>

#define BANK_SIZE 0x4000u
#define ZONE_MASK 0x3FE0u

struct bbc_carrier
{
    bbc_carrier_type_t type;
    unsigned bank;
    size_t size;
    uint8_t view[BANK_SIZE];
    uint8_t image[];
};

typedef struct
{
    const char *id;
    size_t size;
    /* A smaller size the board is also sold with (0 for none): its banks repeat. */
    size_t small;
    /* The bank after a read at off (0 to &3FFF) with the given bank selected. */
    unsigned (*select)(unsigned off, unsigned bank);
    /* Where in the image a read at off finds its byte. */
    size_t (*map)(unsigned off, unsigned bank);
} carrier_def_t;

/* Sixteen K banks, or the 8K scheme: the low 8K is fixed and the high 8K is
 * banked. */
static size_t map16(unsigned off, unsigned bank)
{
    return ((size_t)bank << 14) | (off & 0x3FFFu);
}

static size_t map8(unsigned off, unsigned bank)
{
    return (off & 0x2000u) != 0u ? ((size_t)bank << 13) | (off & 0x1FFFu)
                                 : off & 0x1FFFu;
}

/* Computer Concepts Inter-Word: two 16K banks. */
static unsigned select_cciword(unsigned off, unsigned bank)
{
    switch (off & ZONE_MASK)
    {
    case 0x0060u:
    case 0x3FC0u:
        return 0;
    case 0x0040u:
    case 0x3FA0u:
    case 0x3FE0u:
        return 1;
    default:
        return bank;
    }
}

/* Computer Concepts Inter-Base and Wordwise Plus II: four 16K banks. */
static unsigned select_ccibase(unsigned off, unsigned bank)
{
    unsigned zone = off & ZONE_MASK;

    return zone >= 0x3F80u ? (zone - 0x3F80u) >> 5 : bank;
}

/* Computer Concepts SpellMaster: eight 16K banks. Reading exactly &BFE0
 * returns to bank 0, and only from bank 0 does a zone choose another. */
static unsigned select_ccispell(unsigned off, unsigned bank)
{
    unsigned zone = off & ZONE_MASK;

    if (off == 0x3FE0u)
    {
        return 0;
    }
    if (bank == 0u && zone >= 0x3F00u && zone < 0x3FE0u)
    {
        return (0x3FE0u - zone) >> 5;
    }
    return bank;
}

/* The 8K scheme boards: Quest Paint and ConQuest (four banks), the Wapping
 * Editor (eight) and TED (four). */
static unsigned select_palqst(unsigned off, unsigned bank)
{
    switch (off & ZONE_MASK)
    {
    case 0x0820u:
        return 2;
    case 0x11E0u:
        return 1;
    case 0x12C0u:
        return 3;
    case 0x1340u:
        return 0;
    default:
        return bank;
    }
}

static unsigned select_palwap(unsigned off, unsigned bank)
{
    unsigned zone = off & ZONE_MASK;

    return zone >= 0x1F00u && zone <= 0x1FE0u ? (zone - 0x1F00u) >> 5 : bank;
}

static unsigned select_palted(unsigned off, unsigned bank)
{
    unsigned zone = off & ZONE_MASK;

    return zone >= 0x1F80u && zone <= 0x1FE0u ? (zone - 0x1F80u) >> 5 : bank;
}

/* P.R.E.S. Advanced BASIC Editor (and Plus): two 16K banks, chosen by reads
 * of &BFF8 to &BFFB and &BFFC to &BFFF. The two parts are wired opposite. */
static unsigned select_palabep(unsigned off, unsigned bank)
{
    switch (off & 0x3FFCu)
    {
    case 0x3FF8u:
        return 0;
    case 0x3FFCu:
        return 1;
    default:
        return bank;
    }
}

static unsigned select_palabe(unsigned off, unsigned bank)
{
    unsigned next = select_palabep(off, 2u);

    return next == 2u ? bank : 1u - next;
}

/* Instant Mini Office II: sixteen 8K steps through a 128K image, chosen by
 * the low four bits of a read in &A000 to &A00F. The bank number is ORed into
 * the image address above bit 12, as the board's address lines are. */
static unsigned select_palmo2(unsigned off, unsigned bank)
{
    return (off & 0x3FF0u) == 0x2000u ? off & 0x0Fu : bank;
}

static size_t map_palmo2(unsigned off, unsigned bank)
{
    return ((size_t)bank << 13) | (off & 0x3FFFu);
}

static const carrier_def_t defs[BBC_CARRIER_COUNT] = {
    [BBC_CARRIER_CCIWORD] = {"cciword", 2u * BANK_SIZE, 0u, select_cciword, map16},
    [BBC_CARRIER_CCIBASE] = {"ccibase", 4u * BANK_SIZE, 2u * BANK_SIZE,
                             select_ccibase, map16},
    [BBC_CARRIER_CCISPELL] = {"ccispell", 8u * BANK_SIZE, 0u, select_ccispell,
                              map16},
    [BBC_CARRIER_PALQST] = {"palqst", 4u * 0x2000u, 0u, select_palqst, map8},
    [BBC_CARRIER_PALWAP] = {"palwap", 8u * 0x2000u, 2u * 0x2000u, select_palwap,
                            map8},
    [BBC_CARRIER_PALTED] = {"palted", 4u * 0x2000u, 0u, select_palted, map8},
    [BBC_CARRIER_PALABEP] = {"palabep", 2u * BANK_SIZE, 0u, select_palabep,
                             map16},
    [BBC_CARRIER_PALABE] = {"palabe", 2u * BANK_SIZE, 0u, select_palabe, map16},
    [BBC_CARRIER_PALMO2] = {"palmo2", 8u * BANK_SIZE, 0u, select_palmo2,
                            map_palmo2},
};

static const carrier_def_t *def_of(bbc_carrier_type_t type)
{
    return (unsigned)type > BBC_CARRIER_NONE && (unsigned)type < BBC_CARRIER_COUNT
               ? &defs[type]
               : NULL;
}

const char *bbc_carrier_id(bbc_carrier_type_t type)
{
    const carrier_def_t *d = def_of(type);

    return d != NULL ? d->id : NULL;
}

bbc_carrier_type_t bbc_carrier_from_id(const char *id)
{
    for (unsigned t = BBC_CARRIER_NONE + 1u; id != NULL && t < BBC_CARRIER_COUNT; t++)
    {
        if (strcmp(defs[t].id, id) == 0)
        {
            return (bbc_carrier_type_t)t;
        }
    }
    return BBC_CARRIER_NONE;
}

size_t bbc_carrier_size(bbc_carrier_type_t type)
{
    const carrier_def_t *d = def_of(type);

    return d != NULL ? d->size : 0u;
}

bbc_carrier_t *bbc_carrier_create(bbc_carrier_type_t type, const uint8_t *data,
                                  size_t size)
{
    const carrier_def_t *d = def_of(type);
    bbc_carrier_t *c;

    if (d == NULL || data == NULL || (size != d->size && size != d->small))
    {
        return NULL;
    }
    c = malloc(sizeof(*c) + size);
    if (c == NULL)
    {
        return NULL;
    }
    c->type = type;
    c->bank = 0;
    c->size = size;
    memcpy(c->image, data, size);
    return c;
}

void bbc_carrier_destroy(bbc_carrier_t *carrier)
{
    free(carrier);
}

void bbc_carrier_reset(bbc_carrier_t *carrier)
{
    if (carrier != NULL)
    {
        carrier->bank = 0;
    }
}

uint8_t bbc_carrier_read(bbc_carrier_t *carrier, uint16_t off)
{
    const carrier_def_t *d = &defs[carrier->type];

    carrier->bank = d->select(off, carrier->bank);
    return carrier->image[d->map(off, carrier->bank) & (carrier->size - 1u)];
}

uint8_t bbc_carrier_peek(const bbc_carrier_t *carrier, uint16_t off)
{
    const carrier_def_t *d = &defs[carrier->type];

    return carrier->image[d->map(off, carrier->bank) & (carrier->size - 1u)];
}

bbc_carrier_type_t bbc_carrier_type(const bbc_carrier_t *carrier)
{
    return carrier != NULL ? carrier->type : BBC_CARRIER_NONE;
}

unsigned bbc_carrier_bank(const bbc_carrier_t *carrier)
{
    return carrier != NULL ? carrier->bank : 0u;
}

const uint8_t *bbc_carrier_view(const bbc_carrier_t *carrier)
{
    bbc_carrier_t *c = (bbc_carrier_t *)carrier;

    for (unsigned off = 0; off < BANK_SIZE; off++)
    {
        c->view[off] = bbc_carrier_peek(carrier, (uint16_t)off);
    }
    return c->view;
}

typedef struct
{
    const char *name;
    uint32_t size;
    uint32_t crc;
    const char *carrier;
    const char *whole;
    uint32_t head; /* CRC-32 of the first 32K, for images above 32K */
} known_image_t;

static const known_image_t known[] = {
#include "bbc_carriers.inc"
};

int bbc_carrier_identify(const uint8_t *data, size_t size,
                         bbc_carrier_match_t *match)
{
    uint32_t crc;

    if (data == NULL || match == NULL || size == 0u || size > 0x20000u)
    {
        return 0;
    }
    crc = inflate_crc32(0, data, size);
    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
    {
        if (known[i].crc == crc && known[i].size == size)
        {
            match->name = known[i].name;
            match->carrier_id = known[i].carrier;
            match->type = bbc_carrier_from_id(known[i].carrier);
            match->whole = known[i].whole;
            return 1;
        }
    }
    return 0;
}

int bbc_carrier_identify_head(const uint8_t *head, size_t size,
                              bbc_carrier_match_t *match)
{
    uint32_t crc;

    if (head == NULL || match == NULL || size <= 0x8000u || size > 0x20000u)
    {
        return 0;
    }
    crc = inflate_crc32(0, head, 0x8000u);
    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++)
    {
        if (known[i].size == size && known[i].head == crc)
        {
            match->name = known[i].name;
            match->carrier_id = known[i].carrier;
            match->type = bbc_carrier_from_id(known[i].carrier);
            match->whole = known[i].whole;
            return 1;
        }
    }
    return 0;
}
