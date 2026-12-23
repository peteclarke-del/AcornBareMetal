#ifndef ELK_KEYS_H
#define ELK_KEYS_H

/* The Electron keyboard matrix: 14 columns, one per ROM address line A0 to
 * A13, by 4 rows, the data lines D0 to D3. Key number = 4 * column + row.
 * Layout from the MAME Electron driver (BSD-3-Clause, Wilbert Pol and
 * Nigel Barnes) and the Electron Service Manual. */

#define ELK_KEY_COUNT 56
#define ELK_KEY_BREAK (-1)
#define ELK_KEY_NONE (-2)

#define ELK_KEY_COPY 1
#define ELK_KEY_SPACE 3
#define ELK_KEY_RETURN 6
#define ELK_KEY_DELETE 7
#define ELK_KEY_ESCAPE 52
#define ELK_KEY_CAPS 53
#define ELK_KEY_CTRL 54
#define ELK_KEY_SHIFT 55

/* Key by scenario name, such as "return", "shift" or "a"; ELK_KEY_BREAK
 * (-1, see elk_machine.h) for "break"; ELK_KEY_NONE when unknown. */
int elk_key_by_name(const char *name);

/* Key that types 'ch' and whether SHIFT is held with it. Letters are given
 * as their capitals: the caller decides about caps lock. Returns
 * ELK_KEY_NONE for a character with no key (those on FUNC chords). */
int elk_key_by_char(char ch, int *shift);

/* Electron key for a BBC key number (the numbering the PC keyboard maps use,
 * with 0x100 for BREAK), by the legend on the key. ELK_KEY_NONE for BBC keys
 * the Electron lacks. */
int elk_key_from_bbc_ikn(int ikn);

#endif
