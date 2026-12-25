#include "bbc_romindex.h"

#include "format.h"

#include <stdlib.h>
#include <string.h>

#define FIELDS 8

/* Text that cannot break the line or its fields. */
static void plain(char *to, const char *from, size_t cap)
{
    size_t i = 0;

    for (; from[i] != '\0' && i + 1u < cap; i++)
    {
        to[i] = (unsigned char)from[i] < ' ' ? ' ' : from[i];
    }
    to[i] = '\0';
}

size_t bbc_romindex_format(const bbc_romscan_t *scan, char *out, size_t cap)
{
    size_t len = 0;
    char line[BBC_ROMSCAN_PATH + 160];

    for (int pass = 0; pass <= scan->count; pass++)
    {
        int n;

        if (pass == 0)
        {
            n = bbc_snprintf(line, sizeof(line), BBC_ROMINDEX_HEADER "\n");
        }
        else
        {
            const bbc_romscan_entry_t *e = &scan->entry[pass - 1];
            char title[sizeof(e->info.title)];
            char version[sizeof(e->info.version)];

            plain(title, e->info.title, sizeof(title));
            plain(version, e->info.version, sizeof(version));
            n = bbc_snprintf(line, sizeof(line), "%s\t%u\t%d\t%x\t%d\t%x\t%s\t%s\n",
                             e->path, (unsigned)e->info.size, (int)e->info.kind,
                             (unsigned)e->info.machines, (int)e->info.basis,
                             (unsigned)((e->info.lang ? 1u : 0u) |
                                        (e->info.service ? 2u : 0u) |
                                        (e->info.tube_host ? 16u : 0u)),
                             title, version);
        }
        if (n < 0 || (size_t)n >= sizeof(line))
        {
            continue;
        }
        if (len < cap)
        {
            size_t room = cap - len;

            memcpy(out + len, line, (size_t)n < room ? (size_t)n : room);
        }
        len += (size_t)n;
    }
    if (cap > 0)
    {
        out[len < cap ? len : cap - 1u] = '\0';
    }
    return len;
}

static void copy_field(char *to, size_t cap, const char *from, size_t len)
{
    if (len >= cap)
    {
        len = cap - 1u;
    }
    memcpy(to, from, len);
    to[len] = '\0';
}

/* Split a line at tabs. Returns the number of fields, with the last one
 * taking the rest of the line. */
static int split(char *line, char *field[FIELDS])
{
    int n = 0;

    field[n++] = line;
    while (n < FIELDS)
    {
        char *tab = strchr(field[n - 1], '\t');

        if (tab == NULL)
        {
            break;
        }
        *tab = '\0';
        field[n++] = tab + 1;
    }
    return n;
}

static int parse_line(bbc_romscan_t *scan, char *line)
{
    char *field[FIELDS];
    bbc_romscan_entry_t e;
    unsigned long kind;
    unsigned long basis;
    unsigned long flags;

    if (split(line, field) != FIELDS || strlen(field[0]) >= BBC_ROMSCAN_PATH)
    {
        return -1;
    }
    memset(&e, 0, sizeof(e));
    copy_field(e.path, sizeof(e.path), field[0], strlen(field[0]));
    e.info.size = (size_t)strtoul(field[1], NULL, 10);
    kind = strtoul(field[2], NULL, 10);
    e.info.machines = (uint8_t)strtoul(field[3], NULL, 16);
    basis = strtoul(field[4], NULL, 10);
    flags = strtoul(field[5], NULL, 16);
    if (kind == BBC_ROMSCAN_UNKNOWN || kind > BBC_ROMSCAN_TUBE ||
        basis > BBC_ROMSCAN_BY_FOLDER)
    {
        return -1;
    }
    e.info.kind = (bbc_romscan_kind_t)kind;
    e.info.basis = (bbc_romscan_basis_t)basis;
    e.info.lang = (flags & 1u) != 0;
    e.info.service = (flags & 2u) != 0;
    e.info.tube_host = (flags & 16u) != 0;
    copy_field(e.info.title, sizeof(e.info.title), field[6], strlen(field[6]));
    copy_field(e.info.version, sizeof(e.info.version), field[7],
               strlen(field[7]));
    return bbc_romscan_push(scan, &e);
}

int bbc_romindex_parse(bbc_romscan_t *scan, const char *text, size_t len)
{
    size_t header = strlen(BBC_ROMINDEX_HEADER);
    size_t pos;

    bbc_romscan_clear(scan);
    if (len < header + 1u || memcmp(text, BBC_ROMINDEX_HEADER, header) != 0 ||
        text[header] != '\n')
    {
        return -1;
    }
    pos = header + 1u;
    while (pos < len)
    {
        char line[BBC_ROMSCAN_PATH + 160];
        size_t n = 0;

        while (pos + n < len && text[pos + n] != '\n')
        {
            n++;
        }

        if (n < sizeof(line))
        {
            memcpy(line, text + pos, n);
            line[n] = '\0';
            if (n > 0 && line[n - 1] == '\r')
            {
                line[n - 1] = '\0';
            }
            (void)parse_line(scan, line);
        }
        pos += n + 1u;
    }
    return 0;
}
