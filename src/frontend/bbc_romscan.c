#include "bbc_romscan.h"

#include "format.h"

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

static void sideways_info(const uint8_t *d, size_t len, size_t base,
                          bbc_romscan_info_t *out)
{
    size_t copy = base + d[base + 7u];
    size_t at;

    out->kind = BBC_ROMSCAN_SIDEWAYS;
    out->lang = (d[base + 6u] & 0x40u) != 0u;
    out->service = (d[base + 6u] & 0x80u) != 0u;
    at = take_text(d, base + HEADER_TITLE, copy, out->title,
                   sizeof(out->title));
    if (at + 1u < copy && printable(d[at + 1u]))
    {
        (void)take_text(d, at + 1u, copy, out->version, sizeof(out->version));
    }
    if (out->version[0] == '\0')
    {
        (void)bbc_snprintf(out->version, sizeof(out->version), "v%u",
                           (unsigned)d[base + 8u]);
    }
    if (out->title[0] == '\0')
    {
        (void)bbc_snprintf(out->title, sizeof(out->title), "ROM (%uK)",
                           (unsigned)(out->size / 1024u));
    }
    (void)len;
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

void bbc_romscan_clear(bbc_romscan_t *scan)
{
    scan->count = 0;
    scan->truncated = 0;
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
    return size == 960u || size == 0x1000u || size == 0x2000u ||
           size == 0x4000u || size == 0x8000u || size == 0x20000u;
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

static void add_file(walk_t *w, const char *name, size_t size)
{
    bbc_romscan_t *scan = w->scan;
    bbc_romscan_entry_t *e;
    size_t got = 0;

    if (!rom_name(name) || !rom_size(size))
    {
        return;
    }
    if (scan->count == BBC_ROMSCAN_MAX)
    {
        scan->truncated = 1;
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
    if (w->read(w->context, e->path, scan->buffer, BBC_ROMSCAN_READ, &got) != 0)
    {
        return;
    }
    bbc_romscan_identify(scan->buffer, got, size, &e->info);
    if (e->info.kind != BBC_ROMSCAN_UNKNOWN)
    {
        scan->count++;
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
