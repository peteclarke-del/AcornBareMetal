#include "bbc_romscan.h"

#include <stdlib.h>

#include "bbc_carrier.h"
#include "format.h"
#include "sha256.h"

#include <string.h>

#define HEADER_TITLE 9u

/* A sideways ROM header at base: a type byte with a language or service
 * bit, and "(C)" where the copyright offset points. */
static int sideways_header(const uint8_t *d, size_t len, size_t base)
{
    size_t copy;

    if (base + HEADER_TITLE + 1u >= len || (d[base + 6u] & 0xC0u) == 0u)
    {
        return 0;
    }
    copy = base + d[base + 7u];
    return copy + 4u <= len && d[copy] == 0u && d[copy + 1u] == '(' &&
           d[copy + 2u] == 'C' && d[copy + 3u] == ')';
}

static int printable(uint8_t c)
{
    return c >= 0x20u && c < 0x7Fu;
}

/* Copy the printable text at d[at...] up to a NUL or the limit; returns
 * the offset after it. */
static size_t take_text(const uint8_t *d, size_t at, size_t limit, char *dst,
                        size_t cap)
{
    size_t n = 0;

    while (at < limit && d[at] != 0u && printable(d[at]))
    {
        if (n + 1u < cap)
        {
            dst[n++] = (char)d[at];
        }
        at++;
    }
    dst[n] = '\0';
    return at;
}

/* Filing system ROMs known to answer service calls &FE and &FF with the Tube
 * host code on a Model B or B+: the first 8 bytes of the SHA-256 of the
 * image, each checked by starting a 6502 second processor with it fitted.
 * Other ROMs may carry similar code without answering. */
static const uint8_t k_tube_hosts[][BBC_ROMSCAN_HASH] = {
    {0x0D,0xF7,0x02,0x13,0x08,0x76,0xC6,0x6D}, /* DDOS v3.35 (1984)(Slogger) */
    {0x4D,0x8C,0xBA,0xB5,0x62,0xBF,0x9B,0x3F}, /* Watford Electronics DFS v1.44 (1986)(A.C. Bray)[a] */
    {0x53,0xEF,0x8C,0xB6,0x59,0x93,0x22,0x38}, /* DFS 8271-1770 v2.0l (19xx)(Solidisk) */
    {0x58,0x3B,0x1D,0x66,0x81,0xC1,0x67,0x17}, /* DFS 1770 v1.00 - E00 (1986)(ACP) */
    {0x63,0xB2,0xB9,0xF6,0xF5,0xE4,0x18,0xD3}, /* DFS 1770 v2.2j Issue 2 (19xx)(Solidisk)[a] */
    {0x65,0x3F,0x39,0xD3,0x03,0xAE,0xBC,0x9D}, /* HDFS v1.05 (1989)(AJCD) */
    {0x6A,0x9E,0x3E,0x64,0x1E,0x57,0x01,0xFC}, /* DFS 1770 v2.2d (19xx)(Solidisk) */
    {0x6B,0xE4,0xCF,0x81,0x7D,0xF6,0xB2,0xCE}, /* DFS 1770 v2.1m Issue 2 (19xx)(Solidisk) */
    {0x6E,0x69,0xD8,0xB9,0xEE,0x03,0xEA,0xFA}, /* DFS 1770 v2.2m Issue 2 (19xx)(Solidisk) */
    {0x74,0x08,0x5A,0x0F,0x68,0xA3,0x7C,0x5D}, /* DFS NET - 1119E (19xx)(Roff) */
    {0x74,0x78,0x10,0xE3,0xCC,0x35,0x1F,0x4C}, /* DFS 1770 v2.2n Issue 2 (1986)(Solidisk) */
    {0x83,0xD9,0x7C,0x71,0x70,0xB3,0x5C,0x26}, /* DFS v2.26 (1985)(Acorn) */
    {0x89,0x0F,0x2A,0x62,0x7F,0x58,0xB4,0x34}, /* 2201,248_03_anfs */
    {0x8A,0x6D,0x4C,0x42,0x65,0x9A,0xC4,0x0A}, /* Watford Electronics DFS v1.44 (1986)(A.C. Bray) */
    {0x8F,0xB3,0x9E,0x40,0xBA,0xB8,0x7D,0xA0}, /* ADFS 1770 v1.08 (1986)(ACP) */
    {0x94,0x52,0xFB,0xF8,0x9B,0x9B,0x3F,0x90}, /* DFS v2.22 (1985)(Acorn) */
    {0x96,0x4C,0x9A,0xB3,0x36,0x50,0xB9,0x42}, /* DFS v2.23 (1985)(Acorn) */
    {0xAE,0xCF,0x79,0x3D,0xA7,0xF7,0xDB,0x4F}, /* DFS 1770 v2.1 (19xx)(Solidisk) */
    {0xB5,0x87,0x63,0x07,0xE5,0xFA,0xD7,0x41}, /* Watford Electronics DDFS v1.54T (1987)(A.C. Bray) */
    {0xB7,0xC4,0x25,0x14,0x07,0xD7,0xA3,0x4E}, /* DFS 8271-1770 v2.0j (19xx)(Solidisk) */
    {0xBE,0xF2,0x74,0x49,0x50,0x9D,0x1F,0x8B}, /* DFS v2.20 (1986)(ACP)[a2] */
    {0xC3,0xCF,0x4D,0xDB,0x83,0x6D,0x41,0x03}, /* DDOS v3.45 (1984)(Slogger) */
    {0xC6,0x75,0xF5,0x28,0x00,0xFE,0xDA,0xFB}, /* DFS 8271-1770 v2.00 (1985)(K. Acres) */
    {0xD7,0x47,0x6F,0x67,0xD6,0xA6,0x51,0xE0}, /* DFS 1770 v2.1j Issue 1 (19xx)(Solidisk) */
    {0xE4,0xC9,0x06,0x40,0x97,0x29,0xCE,0x72}, /* DFS v2.25 (1985)(Acorn) */
    {0xE4,0xD6,0xD3,0xA0,0xE8,0x86,0x98,0xF2}, /* DFS 1770 v2.2j Issue 2 (19xx)(Solidisk) */
    {0xE7,0x45,0xE3,0x48,0x95,0x22,0x5A,0x66}, /* dnfs120-201666 */
    {0xED,0x8B,0x44,0xA1,0xD2,0x2C,0x68,0x7F}, /* dfs10 */
    {0xF2,0x4C,0xC5,0xB2,0x20,0x65,0xC3,0xA9}, /* DFS v2.10 (1985)(Acorn) */
    {0xF2,0xF6,0x5B,0x92,0xF5,0x8F,0xEC,0x3B}, /* DDOS v3.15 (1984)(Slogger) */
    {0xF7,0x52,0xE1,0x9E,0x26,0xDF,0x60,0x51}, /* acwddfs225 */
};

int bbc_romscan_hash_tube_host(const uint8_t *hash)
{
    for (size_t i = 0; i < sizeof(k_tube_hosts) / sizeof(k_tube_hosts[0]); i++)
    {
        if (memcmp(k_tube_hosts[i], hash, BBC_ROMSCAN_HASH) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static void image_hash(const uint8_t *data, size_t len, uint8_t *hash);

int bbc_romscan_has_tube_host(const uint8_t *d, size_t len)
{
    uint8_t hash[32];

    image_hash(d, len, hash);
    return bbc_romscan_hash_tube_host(hash);
}

static void sideways_info(const uint8_t *d, size_t len, size_t base,
                          bbc_romscan_info_t *out)
{
    size_t copy = base + d[base + 7u];
    size_t at;

    out->kind = BBC_ROMSCAN_SIDEWAYS;
    out->lang = (d[base + 6u] & 0x40u) != 0u;
    out->service = (d[base + 6u] & 0x80u) != 0u;
    out->tube_host = (uint8_t)bbc_romscan_has_tube_host(d, len);
    at = take_text(d, base + HEADER_TITLE, copy, out->title,
                   sizeof(out->title));
    if (at + 1u < copy && printable(d[at + 1u]))
    {
        (void)take_text(d, at + 1u, copy, out->version, sizeof(out->version));
    }
    if (out->title[0] == '\0')
    {
        (void)bbc_snprintf(out->title, sizeof(out->title), "ROM (%uK)",
                           (unsigned)(out->size / 1024u));
    }
}

/* Whether the 16 KB at base ends in reset and IRQ vectors that point into
 * an operating system at &C000 or above. The NMI vector points at RAM. */
static int os_vectors(const uint8_t *d, size_t len, size_t base)
{
    if (base + 0x4000u > len)
    {
        return 0;
    }
    for (size_t v = 0x3FFCu; v < 0x4000u; v += 2u)
    {
        if (d[base + v + 1u] < 0xC0u)
        {
            return 0;
        }
    }
    return 1;
}

static int contains(const uint8_t *d, size_t len, const char *needle)
{
    size_t n = strlen(needle);

    for (size_t i = 0; i + n <= len; i++)
    {
        if (memcmp(d + i, needle, n) == 0)
        {
            return 1;
        }
    }
    return 0;
}

/* A 6502 second processor's client ROM: 4 KB that ends in a reset vector
 * into itself and names itself "Acorn TUBE ...". */
static int tube_client(const uint8_t *d, size_t len, char *title, size_t cap)
{
    if (len < 0x1000u || d[0xffdu] < 0xf0u)
    {
        return 0;
    }
    for (size_t i = 0; i + 10u <= len; i++)
    {
        if (memcmp(d + i, "Acorn TUBE", 10u) == 0)
        {
            size_t n = 0;

            while (i + n < len && n + 1u < cap && d[i + n] >= 0x20u &&
                   d[i + n] < 0x7fu)
            {
                title[n] = (char)d[i + n];
                n++;
            }
            title[n] = '\0';
            return 1;
        }
    }
    return 0;
}

/* The "OS n.nn" text a system ROM prints, if it has one. */
static int os_version(const uint8_t *d, size_t len, char *dst, size_t cap)
{
    for (size_t i = 0; i + 7u <= len; i++)
    {
        if (memcmp(d + i, "OS ", 3) == 0 && d[i + 3u] >= '0' &&
            d[i + 3u] <= '9' && d[i + 4u] == '.' && d[i + 5u] >= '0' &&
            d[i + 5u] <= '9' && d[i + 6u] >= '0' && d[i + 6u] <= '9')
        {
            memcpy(dst, d + i, 7u);
            dst[7] = '\0';
            return cap > 7u;
        }
    }
    return 0;
}

static void system_info(const uint8_t *d, size_t len, bbc_romscan_info_t *out)
{
    char os[16];
    size_t os_len = len < 0x4000u ? len : 0x4000u;

    out->kind = BBC_ROMSCAN_SYSTEM;
    if (out->size == 0x20000u)
    {
        (void)bbc_snprintf(out->title, sizeof(out->title), "Master 128 ROM image");
    }
    else if (!os_version(d + (len > 0x4000u ? len - 0x4000u : 0u), os_len, os,
                         sizeof(os)))
    {
        (void)bbc_snprintf(out->title, sizeof(out->title), "System ROM");
    }
    else if (contains(d, len, "Acorn Electron"))
    {
        (void)bbc_snprintf(out->title, sizeof(out->title), "Electron %s", os);
    }
    else if (contains(d, len, "Acorn MOS"))
    {
        (void)bbc_snprintf(out->title, sizeof(out->title), "M%s", os);
    }
    else
    {
        (void)bbc_snprintf(out->title, sizeof(out->title), "%s", os);
    }
    if (out->size == 0x8000u)
    {
        (void)bbc_snprintf(out->version, sizeof(out->version), "with BASIC");
    }
}

/* The teletext font: 96 glyphs of 10 rows, space first, "A" drawn. */
static int teletext_font(const uint8_t *d, size_t len)
{
    int blank = 1;
    int drawn = 0;

    if (len < 340u)
    {
        return 0;
    }
    for (size_t i = 0; i < 10u; i++)
    {
        blank = blank && d[i] == 0u;
        drawn = drawn || d[330u + i] != 0u;
    }
    return blank && drawn;
}

/* A whole image of a known carrier board: it is one ROM, not a cartridge pair. */
static int carrier_image(const uint8_t *data, size_t len, size_t size,
                         bbc_romscan_info_t *out)
{
    bbc_carrier_match_t match;
    int known;

    if (len == size)
    {
        known = bbc_carrier_identify(data, size, &match);
    }
    else
    {
        /* Only the first 32K of a larger file is read. */
        known = len == 0x8000u && bbc_carrier_identify_head(data, size, &match);
    }
    if (!known ||
        match.carrier_id == NULL || match.type == BBC_CARRIER_NONE ||
        !sideways_header(data, len, 0u))
    {
        return 0;
    }
    out->carrier = match.carrier_id;
    return 1;
}

void bbc_romscan_identify(const uint8_t *data, size_t len, size_t size,
                          bbc_romscan_info_t *out)
{
    memset(out, 0, sizeof(*out));
    out->size = size;
    if (size == 960u)
    {
        if (teletext_font(data, len))
        {
            out->kind = BBC_ROMSCAN_CHAR;
            (void)bbc_snprintf(out->title, sizeof(out->title), "Teletext font");
        }
    }
    else if (size == 0x1000u && tube_client(data, len, out->title,
                                            sizeof(out->title)))
    {
        out->kind = BBC_ROMSCAN_TUBE;
        (void)bbc_snprintf(out->version, sizeof(out->version), "6502");
    }
    else if (size == 0x1000u && len >= 0x30u && data[0] == 0xf3u &&
             contains(data, 0x30u, "Copyright Acorn Computers"))
    {
        out->kind = BBC_ROMSCAN_TUBE;
        (void)bbc_snprintf(out->title, sizeof(out->title), "Tube Z80 client");
        (void)bbc_snprintf(out->version, sizeof(out->version), "z80");
    }
    else if (size == 0x800u && len >= 0x30u && contains(data, 0x30u, "6809 TUBE"))
    {
        out->kind = BBC_ROMSCAN_TUBE;
        (void)bbc_snprintf(out->title, sizeof(out->title), "Tube 6809 client");
        (void)bbc_snprintf(out->version, sizeof(out->version), "6809");
    }
    else if (size == 0x4000u && contains(data, len, "Acorn TUBE 80"))
    {
        out->kind = BBC_ROMSCAN_TUBE;
        (void)bbc_snprintf(out->title, sizeof(out->title), "Tube 80186 client");
        (void)bbc_snprintf(out->version, sizeof(out->version), "80186");
    }
    else if (size == 0x4000u && contains(data, len, "Acorn ARM Second Processor"))
    {
        out->kind = BBC_ROMSCAN_TUBE;
        (void)bbc_snprintf(out->title, sizeof(out->title), "Tube ARM client");
        (void)bbc_snprintf(out->version, sizeof(out->version), "arm2");
    }
    else if (size >= 0x8000u && carrier_image(data, len, size, out))
    {
        sideways_info(data, len, 0u, out);
    }
    else if (size == 0x20000u)
    {
        system_info(data, len, out);
    }
    else if (size == 0x8000u && sideways_header(data, len, 0u) &&
             sideways_header(data, len, 0x4000u))
    {
        out->kind = BBC_ROMSCAN_CARTRIDGE32;
        (void)bbc_snprintf(out->title, sizeof(out->title), "Cartridge pair");
    }
    else if (size == 0x8000u && os_vectors(data, len, 0x4000u))
    {
        system_info(data, len, out);
    }
    else if (size <= 0x4000u && sideways_header(data, len, 0u))
    {
        sideways_info(data, len, 0u, out);
    }
    else if (size == 0x4000u && sideways_header(data, len, 0x2000u))
    {
        sideways_info(data, len, 0x2000u, out);
    }
    else if (size == 0x4000u && os_vectors(data, len, 0u))
    {
        system_info(data, len, out);
    }
}

void bbc_romscan_free(bbc_romscan_t *scan)
{
    free(scan->entry);
    scan->entry = NULL;
    scan->capacity = 0;
    scan->count = 0;
}

/* Room for one more entry, or 0 with truncated set. */
static int make_room(bbc_romscan_t *scan)
{
    if (scan->count == scan->capacity)
    {
        int capacity = scan->capacity != 0 ? scan->capacity * 2 : 256;
        bbc_romscan_entry_t *grown =
            realloc(scan->entry, (size_t)capacity * sizeof(*grown));

        if (grown == NULL)
        {
            scan->truncated = 1;
            return 0;
        }
        scan->entry = grown;
        scan->capacity = capacity;
    }
    return 1;
}

int bbc_romscan_push(bbc_romscan_t *scan, const bbc_romscan_entry_t *entry)
{
    if (!make_room(scan))
    {
        return -1;
    }
    scan->entry[scan->count++] = *entry;
    return 0;
}

void bbc_romscan_clear(bbc_romscan_t *scan)
{
    scan->count = 0;
    scan->truncated = 0;
    scan->reads = 0;
    scan->fresh = 0;
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static int compare_nocase(const char *a, const char *b)
{
    for (; *a != '\0' && lower(*a) == lower(*b); a++, b++)
    {
    }
    return (unsigned char)lower(*a) - (unsigned char)lower(*b);
}

/* Whether a name looks like a ROM image: no extension, or .rom, .bin, .ic<n>. */
static int rom_name(const char *name)
{
    const char *dot = NULL;

    for (const char *p = name; *p != '\0'; p++)
    {
        if (*p == '.')
        {
            dot = p;
        }
    }
    if (dot == NULL || dot == name)
    {
        return dot == NULL;
    }
    return compare_nocase(dot, ".rom") == 0 || compare_nocase(dot, ".bin") == 0 ||
           (lower(dot[1]) == 'i' && lower(dot[2]) == 'c' && dot[3] != '\0');
}

static int rom_size(size_t size)
{
    return size == 960u || size == 0x800u || size == 0x1000u || size == 0x2000u ||
           size == 0x4000u || size == 0x8000u || size == 0x10000u ||
           size == 0x20000u;
}

static int compare_nocase(const char *a, const char *b);

typedef struct
{
    uint8_t hash[BBC_ROMSCAN_HASH];
    uint8_t machines;
} catalogue_t;

/* Sorted by hash. */
static const catalogue_t k_catalogue[] = {
#include "bbc_romcat.inc"
};

static const struct
{
    const char *name;
    uint8_t machines;
} k_folders[] = {
    {"BBC B", BBC_ROMSCAN_B},
    {"BBC B+", BBC_ROMSCAN_BPLUS},
    {"BBC Master", BBC_ROMSCAN_MASTER},
    {"BBC Master Compact", BBC_ROMSCAN_COMPACT},
    {"Electron", BBC_ROMSCAN_ELECTRON},
    {"BBC B+ and Master", BBC_ROMSCAN_BPLUS | BBC_ROMSCAN_MASTER},
    {"BBC Shared", BBC_ROMSCAN_B | BBC_ROMSCAN_BPLUS | BBC_ROMSCAN_MASTER},
    {"ALL", BBC_ROMSCAN_B | BBC_ROMSCAN_BPLUS | BBC_ROMSCAN_MASTER |
                BBC_ROMSCAN_ELECTRON | BBC_ROMSCAN_COMPACT},
    {"Atom", BBC_ROMSCAN_ATOM}};

size_t bbc_romscan_catalogue_count(void)
{
    return sizeof(k_catalogue) / sizeof(k_catalogue[0]);
}

const uint8_t *bbc_romscan_catalogue_hash(size_t index, uint8_t *machines)
{
    *machines = k_catalogue[index].machines;
    return k_catalogue[index].hash;
}

unsigned bbc_romscan_hash_machines(const uint8_t *hash)
{
    size_t low = 0;
    size_t high = bbc_romscan_catalogue_count();

    while (low < high)
    {
        size_t mid = (low + high) / 2u;
        int c = memcmp(k_catalogue[mid].hash, hash, BBC_ROMSCAN_HASH);

        if (c == 0)
        {
            return k_catalogue[mid].machines;
        }
        if (c < 0)
        {
            low = mid + 1u;
        }
        else
        {
            high = mid;
        }
    }
    return 0u;
}

/* SHA-256 of the first 32 KB of an image. */
static void image_hash(const uint8_t *data, size_t len, uint8_t *hash)
{
    bbc_sha256_ctx_t ctx;

    bbc_sha256_init(&ctx);
    bbc_sha256_update(&ctx, data, len > 0x8000u ? 0x8000u : len);
    bbc_sha256_final(&ctx, hash);
}

static unsigned catalogue_machines(const uint8_t *data, size_t len)
{
    uint8_t hash[32];

    image_hash(data, len, hash);
    return bbc_romscan_hash_machines(hash);
}

/* The machines of every folder name in path, which are all its components
 * but the last. */
static unsigned folder_machines(const char *path)
{
    unsigned machines = 0u;
    const char *part = path;

    for (const char *slash = strchr(part, '/'); slash != NULL;
         part = slash + 1, slash = strchr(part, '/'))
    {
        char name[24];
        size_t n = (size_t)(slash - part);

        if (n >= sizeof(name))
        {
            continue;
        }
        memcpy(name, part, n);
        name[n] = '\0';
        for (size_t i = 0; i < sizeof(k_folders) / sizeof(k_folders[0]); i++)
        {
            if (compare_nocase(name, k_folders[i].name) == 0)
            {
                machines |= k_folders[i].machines;
            }
        }
    }
    return machines;
}

void bbc_romscan_classify(const char *path, const uint8_t *data, size_t len,
                          bbc_romscan_info_t *info)
{
    unsigned machines = catalogue_machines(data, len);

    info->basis = BBC_ROMSCAN_BY_HASH;
    if (machines == 0u)
    {
        machines = folder_machines(path);
        info->basis = BBC_ROMSCAN_BY_FOLDER;
    }
    if (machines == 0u)
    {
        info->basis = BBC_ROMSCAN_NOT_KNOWN;
    }
    info->machines = (uint8_t)machines;
}

#define SUBFOLDERS 40
#define NAME_MAX_LEN 80

typedef struct
{
    bbc_romscan_t *scan;
    bbc_romscan_read_fn read;
    void *context;
    const char *folder;
    char sub[SUBFOLDERS][NAME_MAX_LEN];
    int subs;
} walk_t;

static int join(char *dst, size_t cap, const char *folder, const char *name)
{
    return (folder[0] != '\0' ? bbc_snprintf(dst, cap, "%s/%s", folder, name)
                              : bbc_snprintf(dst, cap, "%s", name)) < (int)cap;
}

static void note_read(bbc_romscan_t *scan)
{
    scan->reads++;
    if (scan->progress != NULL)
    {
        scan->progress(scan->progress_context, scan->reads);
    }
}

/* The index entry for a path, if it holds that file at this size. */
static const bbc_romscan_entry_t *indexed(const bbc_romscan_t *index,
                                          const char *path, size_t size)
{
    for (int i = 0; i < index->count; i++)
    {
        const bbc_romscan_entry_t *e = &index->entry[i];

        if (e->info.size == size && strcmp(e->path, path) == 0)
        {
            return e;
        }
    }
    return NULL;
}

static void add_file(walk_t *w, const char *name, size_t size)
{
    bbc_romscan_t *scan = w->scan;
    bbc_romscan_entry_t *e;
    size_t got = 0;

    if (!rom_name(name) || !rom_size(size))
    {
        return;
    }
    if (!make_room(scan))
    {
        return;
    }
    e = &scan->entry[scan->count];
    if (!join(e->path, sizeof(e->path), w->folder, name))
    {
        return;
    }
    for (int i = 0; i < scan->count; i++)
    {
        if (strcmp(scan->entry[i].path, e->path) == 0)
        {
            return;
        }
    }
    if (scan->index != NULL)
    {
        const bbc_romscan_entry_t *known = indexed(scan->index, e->path, size);

        if (known != NULL)
        {
            scan->entry[scan->count++] = *known;
            return;
        }
    }
    if (w->read(w->context, e->path, scan->buffer, BBC_ROMSCAN_READ, &got) != 0)
    {
        return;
    }
    note_read(scan);
    bbc_romscan_identify(scan->buffer, got, size, &e->info);
    if (e->info.kind != BBC_ROMSCAN_UNKNOWN)
    {
        bbc_romscan_classify(e->path, scan->buffer, got, &e->info);
        scan->count++;
        scan->fresh++;
    }
}

static void walk_add(void *list, const char *name, int is_dir, size_t size)
{
    walk_t *w = list;

    if (name[0] == '.' || strlen(name) >= NAME_MAX_LEN)
    {
        return;
    }
    if (!is_dir)
    {
        add_file(w, name, size);
    }
    else if (w->subs < SUBFOLDERS)
    {
        memcpy(w->sub[w->subs++], name, strlen(name) + 1u);
    }
}

int bbc_romscan_add_path(bbc_romscan_t *scan, bbc_romscan_read_fn read,
                         void *context, const char *path)
{
    bbc_romscan_entry_t *e;
    size_t got = 0;

    if (!make_room(scan))
    {
        return -1;
    }
    e = &scan->entry[scan->count];
    if (bbc_snprintf(e->path, sizeof(e->path), "%s", path) >=
            (int)sizeof(e->path) ||
        read(context, path, scan->buffer, BBC_ROMSCAN_READ, &got) != 0)
    {
        return -1;
    }
    note_read(scan);
    bbc_romscan_identify(scan->buffer, got, got, &e->info);
    if (e->info.kind == BBC_ROMSCAN_UNKNOWN)
    {
        return -1;
    }
    bbc_romscan_classify(e->path, scan->buffer, got, &e->info);
    scan->count++;
    return 0;
}

int bbc_romscan_folder(bbc_romscan_t *scan, bbc_romscan_list_fn list,
                       bbc_romscan_read_fn read, void *context,
                       const char *folder, int depth)
{
    walk_t w;

    w.scan = scan;
    w.read = read;
    w.context = context;
    w.folder = folder;
    w.subs = 0;
    if (list(context, folder, walk_add, &w) != 0)
    {
        return -1;
    }
    for (int i = 0; depth > 0 && i < w.subs; i++)
    {
        char path[BBC_ROMSCAN_PATH];

        if (join(path, sizeof(path), folder, w.sub[i]))
        {
            (void)bbc_romscan_folder(scan, list, read, context, path, depth - 1);
        }
    }
    return 0;
}

static int entry_before(const bbc_romscan_entry_t *a,
                        const bbc_romscan_entry_t *b)
{
    int c = compare_nocase(a->info.title, b->info.title);

    return c != 0 ? c < 0 : compare_nocase(a->path, b->path) < 0;
}

void bbc_romscan_sort(bbc_romscan_t *scan)
{
    for (int i = 1; i < scan->count; i++)
    {
        bbc_romscan_entry_t e = scan->entry[i];
        int j = i;

        for (; j > 0 && entry_before(&e, &scan->entry[j - 1]); j--)
        {
            scan->entry[j] = scan->entry[j - 1];
        }
        scan->entry[j] = e;
    }
}
