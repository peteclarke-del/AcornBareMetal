#ifndef BBC_ROMSCAN_H
#define BBC_ROMSCAN_H

/* Telling ROM images apart by their contents, for the menu's ROM lists. */

#include <stddef.h>
#include <stdint.h>

typedef enum
{
    BBC_ROMSCAN_UNKNOWN = 0,
    BBC_ROMSCAN_SYSTEM,
    BBC_ROMSCAN_CHAR,
    BBC_ROMSCAN_SIDEWAYS,
    BBC_ROMSCAN_CARTRIDGE32
} bbc_romscan_kind_t;

typedef struct
{
    bbc_romscan_kind_t kind;
    size_t size;
    char title[40];
    char version[16];
    /* Sideways ROM header flags: has a language entry, has a service entry. */
    uint8_t lang;
    uint8_t service;
} bbc_romscan_info_t;

/* Classify an image of size bytes from its first `len` bytes (at least
 * 32 KB of them, or all of a smaller image). Always fills out. */
void bbc_romscan_identify(const uint8_t *data, size_t len, size_t size,
                          bbc_romscan_info_t *out);

#endif
