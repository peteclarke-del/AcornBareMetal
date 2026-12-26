#ifndef BBC_PCKBD_H
#define BBC_PCKBD_H
/* The USB keyboard that is connected, drawn as a PC keyboard with each key
 * marked with what it does on the machine. The functions come from the live
 * key map (bbc_keymap_usb) and the BBC legends of bbc_kbdlay; the keys the
 * emulator keeps for itself come from bbc_hotkey.h. */
#include "bbc_kbdlay.h"

#include <stdint.h>

/* The key rows are drawn into the same text grid as bbc_kbdlay. */
#define BBC_PCKBD_COLS BBC_KBDLAY_COLS
#define BBC_PCKBD_ROWS BBC_KBDLAY_ROWS

typedef enum
{
    BBC_PCKBD_ISO, /* UK and most of Europe: the default */
    BBC_PCKBD_ANSI
} bbc_pckbd_variant_t;

/* Usages for the modifier keys, which a report carries as bits. */
#define BBC_PCKBD_LCTRL 0xE0u
#define BBC_PCKBD_LSHIFT 0xE1u
#define BBC_PCKBD_LALT 0xE2u
#define BBC_PCKBD_RCTRL 0xE4u
#define BBC_PCKBD_RSHIFT 0xE5u
#define BBC_PCKBD_RALT 0xE6u

typedef struct
{
    uint8_t usage;
    uint8_t x;   /* text column of the left edge */
    uint8_t row; /* key row, 0 is the function key row */
    uint8_t w;   /* width in text columns, with one column between keys */
    const char *cap;
} bbc_pckbd_key_t;

const bbc_pckbd_key_t *bbc_pckbd_keys(bbc_pckbd_variant_t variant,
                                      unsigned *count);

/* What the key does on the machine: a BBC legend, or NULL when it does
 * nothing. A key with no function on the machine (has(ikn) is 0; NULL keeps
 * all) has none. */
const char *bbc_pckbd_function(unsigned usage, int (*has)(int ikn));

/* The layout the keys a keyboard sends point to. seen is kept by the caller,
 * starts at 0 and takes every report's keys. A keyboard that has sent the US
 * backslash and never the UK keys is ANSI. */
bbc_pckbd_variant_t bbc_pckbd_variant(uint8_t *seen, const uint8_t keys[6]);

/* Draw into text and cell (BBC_PCKBD_ROWS rows of BBC_PCKBD_COLS + 1
 * characters, and the same of menu cell attributes). */
void bbc_pckbd_render(char text[BBC_PCKBD_ROWS][BBC_PCKBD_COLS + 1],
                      uint8_t cell[BBC_PCKBD_ROWS][BBC_PCKBD_COLS],
                      bbc_pckbd_variant_t variant, int (*has)(int ikn),
                      const char *title);

#endif
