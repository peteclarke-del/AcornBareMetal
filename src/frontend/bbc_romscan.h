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

/* Folder listing: call add for each entry and return 0, or -1 if the folder
 * cannot be read. */
typedef void (*bbc_romscan_add_fn)(void *list, const char *name, int is_dir,
                                   size_t size);
typedef int (*bbc_romscan_list_fn)(void *context, const char *folder,
                                   bbc_romscan_add_fn add, void *list);
/* Read up to cap bytes from the start of a file into buf, set *len to how
 * many, and return 0, or -1 if it cannot be read. */
typedef int (*bbc_romscan_read_fn)(void *context, const char *path,
                                   uint8_t *buf, size_t cap, size_t *len);

#define BBC_ROMSCAN_MAX 600
#define BBC_ROMSCAN_PATH 192
#define BBC_ROMSCAN_READ 0x8000u

typedef struct
{
    char path[BBC_ROMSCAN_PATH];
    bbc_romscan_info_t info;
} bbc_romscan_entry_t;

typedef struct
{
    bbc_romscan_entry_t entry[BBC_ROMSCAN_MAX];
    int count;
    /* More ROMs were found than fit. */
    int truncated;
    uint8_t buffer[BBC_ROMSCAN_READ];
} bbc_romscan_t;

void bbc_romscan_clear(bbc_romscan_t *scan);

/* Add the ROM images in a folder, and in the folders below it down to
 * depth levels. A name with no extension, or .rom, .bin or .ic<n>, and a
 * size a ROM can have, is read and identified; the rest are skipped.
 * Returns -1 if the folder cannot be listed. */
int bbc_romscan_folder(bbc_romscan_t *scan, bbc_romscan_list_fn list,
                       bbc_romscan_read_fn read, void *context,
                       const char *folder, int depth);

/* Order the entries by title, then by path. */
void bbc_romscan_sort(bbc_romscan_t *scan);

#endif
