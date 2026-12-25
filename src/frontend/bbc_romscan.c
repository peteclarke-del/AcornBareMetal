#include "bbc_romscan.h"

#include <stdlib.h>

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

/* Whether a sideways ROM carries the Tube host code of a filing system: a
 * service entry, many absolute accesses to the Tube registers at &FEE0-&FEE7,
 * and the compares for service calls &FE and &FF. A static check; it does not
 * run the service handler. */
int bbc_romscan_has_tube_host(const uint8_t *d, size_t len)
{
    unsigned refs = 0;
    int c_fe = 0;
    int c_ff = 0;

    if (len > 0x4000u)
    {
        len = 0x4000u;
    }
    if (len < 0x100u || (d[6] & 0x80u) == 0u)
    {
        return 0;
    }
    for (size_t i = 0; i + 2u < len; i++)
    {
        switch (d[i])
        {
        case 0xADu:
        case 0x8Du:
        case 0xAEu:
        case 0x8Eu:
        case 0xACu:
        case 0x8Cu:
        case 0xCDu:
        case 0x2Cu:
            if (d[i + 2u] == 0xFEu && d[i + 1u] >= 0xE0u && d[i + 1u] <= 0xE7u)
            {
                refs++;
            }
            break;
        case 0xC9u:
            c_fe = c_fe || d[i + 1u] == 0xFEu;
            c_ff = c_ff || d[i + 1u] == 0xFFu;
            break;
        default:
            break;
        }
    }
    return refs >= 8u && c_fe && c_ff;
}

static void sideways_info(const uint8_t *d, size_t len, size_t base,
                          bbc_romscan_info_t *out)
{
    size_t copy = base + d[base + 7u];
    size_t at;

    out->kind = BBC_ROMSCAN_SIDEWAYS;
    out->lang = (d[base + 6u] & 0x40u) != 0u;
    out->service = (d[base + 6u] & 0x80u) != 0u;
    out->tube_host = base == 0u && bbc_romscan_has_tube_host(d, len);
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
           size == 0x4000u || size == 0x8000u || size == 0x20000u;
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

static unsigned catalogue_machines(const uint8_t *data, size_t len)
{
    bbc_sha256_ctx_t ctx;
    uint8_t hash[32];

    bbc_sha256_init(&ctx);
    bbc_sha256_update(&ctx, data, len);
    bbc_sha256_final(&ctx, hash);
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
