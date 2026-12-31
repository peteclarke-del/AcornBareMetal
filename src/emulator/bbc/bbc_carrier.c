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
    uint8_t image[];
};

typedef struct
{
    const char *id;
    size_t size;
    /* A smaller size the board is also sold with (0 for none): its banks repeat. */
    size_t small;
    /* The bank a read of this 32-byte zone selects, or -1 to keep the bank. */
    int (*zone)(unsigned zone);
} carrier_def_t;

/* Computer Concepts Inter-Word: two 16K banks. */
static int zone_cciword(unsigned zone)
{
    switch (zone)
    {
    case 0x0060u:
    case 0x3FC0u:
        return 0;
    case 0x0040u:
    case 0x3FA0u:
    case 0x3FE0u:
        return 1;
    default:
        return -1;
    }
}

/* Computer Concepts Inter-Base and Wordwise Plus II: four 16K banks. */
static int zone_ccibase(unsigned zone)
{
    return zone >= 0x3F80u ? (int)((zone - 0x3F80u) >> 5) : -1;
}

static const carrier_def_t defs[BBC_CARRIER_COUNT] = {
    [BBC_CARRIER_CCIWORD] = {"cciword", 2u * BANK_SIZE, 0u, zone_cciword},
    [BBC_CARRIER_CCIBASE] = {"ccibase", 4u * BANK_SIZE, 2u * BANK_SIZE,
                             zone_ccibase},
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
    int bank = defs[carrier->type].zone(off & ZONE_MASK);

    if (bank >= 0)
    {
        carrier->bank = (unsigned)bank;
    }
    return carrier->image[((size_t)carrier->bank * BANK_SIZE + (off & 0x3FFFu)) & (carrier->size - 1u)];
}

uint8_t bbc_carrier_peek(const bbc_carrier_t *carrier, uint16_t off)
{
    return carrier->image[((size_t)carrier->bank * BANK_SIZE + (off & 0x3FFFu)) & (carrier->size - 1u)];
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
    return carrier->image + (((size_t)carrier->bank * BANK_SIZE) & (carrier->size - 1u));
}

typedef struct
{
    const char *name;
    uint32_t size;
    uint32_t crc;
    const char *carrier;
    const char *whole;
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
