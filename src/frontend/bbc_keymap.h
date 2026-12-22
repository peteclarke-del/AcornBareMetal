#ifndef BBC_KEYMAP_H
#define BBC_KEYMAP_H

#include <stdint.h>

/* USB boot-protocol keyboard reports to BBC keyboard matrix events.
 *
 * Keys map by position on a UK PC keyboard: the key in the place of a BBC
 * key presses that key, so shifted symbols follow the BBC legends. The
 * function keys F1 to F9 are f1 to f9, F10 is f0, F12 is BREAK and End is
 * COPY. */

#define BBC_KEY_NONE (-1)
#define BBC_KEY_BREAK 0x100

/* A BBC internal key number (row << 4 | column), BBC_KEY_BREAK or
 * BBC_KEY_NONE for a HID usage code. */
int bbc_keymap_usb(uint8_t usage);

typedef void (*bbc_key_sink_t)(void *context, int key, int down);

/* The last report seen, so that each new one becomes key changes. */
typedef struct {
    uint8_t modifiers;
    uint8_t keys[6];
} bbc_usb_keys_t;

/* Send the changes from the previous report to this one: releases first,
 * then presses. Reports the keyboard marks as rollover errors are ignored. */
void bbc_keymap_usb_report(bbc_usb_keys_t *state, uint8_t modifiers,
                           const uint8_t keys[6], bbc_key_sink_t sink,
                           void *context);

/* Send a press for every key held now, for after a reset clears the
 * matrix while SHIFT or another key is still down. */
void bbc_keymap_usb_held(const bbc_usb_keys_t *state, bbc_key_sink_t sink,
                         void *context);

#endif
