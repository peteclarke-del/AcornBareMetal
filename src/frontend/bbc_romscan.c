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

void bbc_romscan_identify(const uint8_t *data, size_t len, size_t size,
                          bbc_romscan_info_t *out)
{
    memset(out, 0, sizeof(*out));
    out->size = size;
    if (sideways_header(data, len, 0u))
    {
        sideways_info(data, len, 0u, out);
    }
    else if (size >= 0x4000u && sideways_header(data, len, 0x2000u))
    {
        sideways_info(data, len, 0x2000u, out);
    }
}
