#ifndef BBC_CARRIER_H
#define BBC_CARRIER_H

#include <stddef.h>
#include <stdint.h>

/* A sideways ROM carrier: a board that holds more than one 16K image (or
 * 8K pieces of it) behind a single slot and switches banks when the CPU reads
 * particular addresses in &8000-&BFFF. */
typedef enum
{
    BBC_CARRIER_NONE = 0,
    BBC_CARRIER_CCIWORD, /* Computer Concepts, 32K: Inter-Word, AMX Design */
    BBC_CARRIER_CCIBASE, /* Computer Concepts, 64K or 32K: Inter-Base, Wordwise Plus II */
    BBC_CARRIER_CCISPELL, /* Computer Concepts, 128K: SpellMaster, Mega3 */
    BBC_CARRIER_PALQST,   /* 32K, 8K banks: Quest Paint, ConQuest, PCB Designer */
    BBC_CARRIER_PALWAP,   /* 64K or 16K, 8K banks: Wapping Editor */
    BBC_CARRIER_PALTED,   /* 32K, 8K banks: TED */
    BBC_CARRIER_PALABEP,  /* 32K: Advanced BASIC Editor Plus */
    BBC_CARRIER_PALABE,   /* 32K: Advanced BASIC Editor, BASIC Editor and Toolkit */
    BBC_CARRIER_PALMO2,   /* 128K: Instant Mini Office II */
    BBC_CARRIER_COUNT
} bbc_carrier_type_t;

typedef struct bbc_carrier bbc_carrier_t;

/* What a known image is. A whole image names its carrier; a partial dump
 * (half of an image, or one 16K piece) names the whole image wanted. */
typedef struct
{
    const char *name;
    const char *carrier_id; /* NULL for a partial dump */
    bbc_carrier_type_t type; /* BBC_CARRIER_NONE when no emulated carrier fits */
    const char *whole;      /* for a partial dump: the title of the whole image */
} bbc_carrier_match_t;

/* Look an image up by size and CRC-32. Returns 1 and fills match when it is
 * one that needs a carrier or is part of one, 0 otherwise. */
int bbc_carrier_identify(const uint8_t *data, size_t size,
                         bbc_carrier_match_t *match);

/* The same for an image above 32K when only its first 32K is at hand (the ROM
 * list reads that much): matches on size and the CRC-32 of those 32K. */
int bbc_carrier_identify_head(const uint8_t *head, size_t size,
                              bbc_carrier_match_t *match);

/* The short name used in acorn.ini, or NULL for an unknown type. */
const char *bbc_carrier_id(bbc_carrier_type_t type);
bbc_carrier_type_t bbc_carrier_from_id(const char *id);
/* The image size the type needs, 0 for none. */
size_t bbc_carrier_size(bbc_carrier_type_t type);

/* A carrier holding a copy of the image; NULL when the size does not match. */
bbc_carrier_t *bbc_carrier_create(bbc_carrier_type_t type, const uint8_t *data,
                                  size_t size);
void bbc_carrier_destroy(bbc_carrier_t *carrier);
/* Power-on state. A BREAK leaves the bank as it is. */
void bbc_carrier_reset(bbc_carrier_t *carrier);
/* A CPU read at offset off (0 to &3FFF) of the slot: applies the switching
 * zone, then returns the byte from the bank now selected. */
uint8_t bbc_carrier_read(bbc_carrier_t *carrier, uint16_t off);
/* The byte a read would return, with no bank change. */
uint8_t bbc_carrier_peek(const bbc_carrier_t *carrier, uint16_t off);
bbc_carrier_type_t bbc_carrier_type(const bbc_carrier_t *carrier);
unsigned bbc_carrier_bank(const bbc_carrier_t *carrier);
/* The 16K the CPU sees now, for a memory view. The carrier owns the buffer,
 * which the next call overwrites: call it only from the thread that runs the
 * machine. */
const uint8_t *bbc_carrier_view(const bbc_carrier_t *carrier);

#endif
