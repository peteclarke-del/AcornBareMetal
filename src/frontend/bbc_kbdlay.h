#ifndef BBC_KBDLAY_H
#define BBC_KBDLAY_H

#include "bbc_hotkey.h"

/* The BBC keyboard as a grid of text cells, each BBC key with the PC key that
 * presses it. The PC label is found by looking the BBC key up in the live
 * USB map (bbc_keymap_usb), so it follows that map. */

#define BBC_KBDLAY_COLS 80
#define BBC_KBDLAY_ROWS 32

/* USB usage of the key that shows the overlay (Scroll Lock). */
#define BBC_KBDLAY_USB_HOTKEY BBC_HOTKEY_KEYBOARD_USAGE

/* What the keys come from. Only USB exists; a real Acorn keyboard on a GPIO
 * matrix is drawn with bbc_kbdlay_render(), a PC keyboard with bbc_pckbd. */
typedef enum {
    BBC_INPUT_USB,
    BBC_INPUT_ACORN_MATRIX
} bbc_input_source_t;

typedef struct {
    int ikn;            /* BBC key number, 0x100 for BREAK */
    unsigned char x;    /* text column of the left edge */
    unsigned char row;  /* key row, 0 is the function key row */
    unsigned char w;    /* width in text columns */
    const char *legend; /* BBC legend */
} bbc_kbdlay_key_t;

/* The B, B+ and Master 128 keys. The Master keypad is not on the layout
 * because the PC maps have no keys for it. */
const bbc_kbdlay_key_t *bbc_kbdlay_keys(unsigned *count);

/* Name of the first PC key the USB map sends to this BBC key, or NULL when
 * no PC key does (SHIFT LOCK). SHIFT and CTRL are the PC modifiers. */
const char *bbc_kbdlay_pc_label(int ikn);

/* Name of a USB usage as printed on a UK PC keyboard; NULL if unnamed. */
const char *bbc_kbdlay_usage_name(unsigned usage);

/* Draw into text[BBC_KBDLAY_ROWS][BBC_KBDLAY_COLS + 1], each row ending in
 * NUL: a title, then per key the BBC legend and under it the PC key. Keys for
 * which has(ikn) is 0 are left out (has NULL keeps all). */
void bbc_kbdlay_render(char text[BBC_KBDLAY_ROWS][BBC_KBDLAY_COLS + 1],
                       int (*has)(int ikn), const char *title);

#endif
