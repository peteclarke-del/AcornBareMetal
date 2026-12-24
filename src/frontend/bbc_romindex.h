#ifndef BBC_ROMINDEX_H
#define BBC_ROMINDEX_H

/* A text index of the ROM images on a card, so they need not all be read
 * each time the menu looks for them. A first line "ACORN ROM INDEX 1", then
 * a line per ROM of tab-separated fields:
 *   path  size  kind  machines(hex)  basis  flags(hex)  title  version
 * where path is from the card root, kind and basis are the bbc_romscan
 * enumerations as numbers, and flags is 1 for a language entry and 2 for a
 * service entry. */

#include "bbc_romscan.h"

#include <stddef.h>

/* Its file name, in the ROM folder. */
#define BBC_ROMINDEX_FILE "INDEX.TXT"
#define BBC_ROMINDEX_HEADER "ACORN ROM INDEX 1"

/* Replace the entries of scan with those in text. Returns 0, or -1 if text
 * is not an index of this version (scan is then empty). A bad line is
 * skipped. */
int bbc_romindex_parse(bbc_romscan_t *scan, const char *text, size_t len);

/* Write the index of the entries of scan. Returns the length, which is
 * more than cap when it did not fit (nothing past cap is written). */
size_t bbc_romindex_format(const bbc_romscan_t *scan, char *out, size_t cap);

#endif
