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
    BBC_ROMSCAN_CARTRIDGE32,
    /* The client ROM of a second processor, which runs on the parasite side.
     * Its version field names the processor family: "6502" or "z80". */
    BBC_ROMSCAN_TUBE
} bbc_romscan_kind_t;

/* The machines a ROM works on, as bits. The Master Compact and the Atom are
 * not machines the emulator runs; their ROMs are never offered. */
#define BBC_ROMSCAN_B 0x01u
#define BBC_ROMSCAN_BPLUS 0x02u
#define BBC_ROMSCAN_MASTER 0x04u
#define BBC_ROMSCAN_ELECTRON 0x08u
#define BBC_ROMSCAN_COMPACT 0x10u
#define BBC_ROMSCAN_ATOM 0x20u

/* How the machines of a ROM were decided. */
typedef enum
{
    BBC_ROMSCAN_NOT_KNOWN = 0,
    BBC_ROMSCAN_BY_HASH,
    BBC_ROMSCAN_BY_FOLDER
} bbc_romscan_basis_t;

typedef struct
{
    bbc_romscan_kind_t kind;
    size_t size;
    char title[40];
    char version[16];
    /* Sideways ROM header flags: has a language entry, has a service entry. */
    uint8_t lang;
    uint8_t service;
    /* Carries a filing system's Tube host code (see below). */
    uint8_t tube_host;
    /* The id of the carrier board a known image sits on, or NULL. */
    const char *carrier;
    /* The machines it works on (BBC_ROMSCAN_*, 0 if unknown) and why. */
    uint8_t machines;
    bbc_romscan_basis_t basis;
} bbc_romscan_info_t;

/* The catalogue holds the first BBC_ROMSCAN_HASH bytes of the SHA-256 of each
 * known image's first 32 KB. It gives its size, an entry by index (hash and
 * machines), and the machines of an image by its SHA-256 (0 if not in it). */
#define BBC_ROMSCAN_HASH 8
size_t bbc_romscan_catalogue_count(void);
const uint8_t *bbc_romscan_catalogue_hash(size_t index, uint8_t *machines);
unsigned bbc_romscan_hash_machines(const uint8_t *hash);

/* Decide which machines a ROM works on and set machines and basis. First the
 * catalogue of known images, by the SHA-256 of the first 32 KB (len bytes
 * here); then the folder it sits in, by name ("BBC B", "BBC B+", "BBC Master",
 * "BBC Master Compact", "Electron", "BBC B+ and Master", "BBC Shared", "ALL",
 * "Atom"). Otherwise it is unknown and works on no machine. */
void bbc_romscan_classify(const char *path, const uint8_t *data, size_t len,
                          bbc_romscan_info_t *info);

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

#define BBC_ROMSCAN_PATH 192
#define BBC_ROMSCAN_READ 0x8000u

/* Whether an image is a filing system ROM known to carry working Tube host
 * code (it answers service calls &FE and &FF), by the hash of its first
 * 32 KB. */
int bbc_romscan_has_tube_host(const uint8_t *data, size_t len);
int bbc_romscan_hash_tube_host(const uint8_t *hash);

typedef struct
{
    char path[BBC_ROMSCAN_PATH];
    bbc_romscan_info_t info;
} bbc_romscan_entry_t;

typedef struct bbc_romscan
{
    /* Grown as ROMs are found. */
    bbc_romscan_entry_t *entry;
    int count;
    int capacity;
    /* A scan to take already-known ROMs from, so the files are not read
     * again: an entry whose path and size match the listing is copied. */
    const struct bbc_romscan *index;
    /* ROMs identified by reading a file, not copied from the index. */
    int fresh;
    /* No memory for more ROMs. */
    int truncated;
    /* Called after each file read, with the number read so far. */
    void (*progress)(void *context, int reads);
    void *progress_context;
    int reads;
    uint8_t buffer[BBC_ROMSCAN_READ];
} bbc_romscan_t;

/* A scan must start zeroed (static, or from calloc). Clear forgets the ROMs
 * found and keeps the storage; free releases it. */
void bbc_romscan_clear(bbc_romscan_t *scan);
void bbc_romscan_free(bbc_romscan_t *scan);
/* Append a copy of an entry. Returns -1 when there is no memory. */
int bbc_romscan_push(bbc_romscan_t *scan, const bbc_romscan_entry_t *entry);

/* Add the ROM images in a folder, and in the folders below it down to
 * depth levels. A name with no extension, or .rom, .bin or .ic<n>, and a
 * size a ROM can have, is read and identified; the rest are skipped.
 * Returns -1 if the folder cannot be listed. */
int bbc_romscan_folder(bbc_romscan_t *scan, bbc_romscan_list_fn list,
                       bbc_romscan_read_fn read, void *context,
                       const char *folder, int depth);

/* Add one file by its path, as the folder scan would, without listing
 * anything. Returns -1 if it cannot be read or is not a ROM image. */
int bbc_romscan_add_path(bbc_romscan_t *scan, bbc_romscan_read_fn read,
                         void *context, const char *path);

/* Order the entries by title, then by path. */
void bbc_romscan_sort(bbc_romscan_t *scan);

#endif
