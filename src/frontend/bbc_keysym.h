#ifndef BBC_KEYSYM_H
#define BBC_KEYSYM_H

#include <stdint.h>

#include "bbc_keymap.h"

/* X11 keysyms, as a VNC viewer sends them, to BBC keyboard matrix events.
 *
 * Unlike the USB map, which goes by position, these keys go by character:
 * a keysym for a printable character gives the BBC key whose legend shows
 * that character, and whether the BBC SHIFT key must be down for it. The
 * function keys F1 to F9 are f1 to f9, F10 is f0, F12 and Pause are BREAK and End is
 * COPY. F11 is the menu hotkey and is no BBC key. */

#define BBC_KEYSYM_F11 0xFFC8u

/* Scroll Lock shows the keyboard overlay; it is no BBC key either. */
#define BBC_KEYSYM_SCROLL_LOCK 0xFF14u

/* Page Up steps the fast forward mode and Page Down held runs it unlimited;
 * neither is a BBC key. The menu uses them while it is open. */
#define BBC_KEYSYM_PAGE_UP 0xFF55u
#define BBC_KEYSYM_PAGE_DOWN 0xFF56u

/* A BBC internal key number (row << 4 | column), BBC_KEY_BREAK or
 * BBC_KEY_NONE. *shift is set to 1 if the key needs SHIFT down, 0 if it
 * needs SHIFT up and -1 if the user's own SHIFT is kept. */
int bbc_keysym_bbc(uint32_t keysym, int *shift);

/* The USB HID usage of a keysym for the run-time menu and its hotkey
 * (letters, digits, Return, Escape, BackSpace, Delete, Tab, space, arrows,
 * Home, End, Page Up, Page Down and F1 to F12), or 0. Capital letters give
 * the usage of the letter; the viewer's Shift keys are the caller's. */
uint8_t bbc_keysym_usb(uint32_t keysym);

#define BBC_KEYSYM_HELD 8

typedef struct {
    uint8_t shift_keys; /* bit 0 left Shift, bit 1 right Shift: the user's */
    uint8_t bbc_shift;  /* SHIFT as the BBC sees it */
    uint8_t count;
    struct {
        int16_t key;
        int8_t shift; /* the SHIFT state the key forces, or -1 */
    } held[BBC_KEYSYM_HELD];
} bbc_keysym_state_t;

/* One key change from the viewer. The BBC SHIFT is changed first when the
 * key needs it different from what the BBC sees, and put back to the
 * user's own when the key is released. Releases match by BBC key, so a
 * viewer may release with a different keysym than it pressed. A zeroed
 * state is the initial one. */
void bbc_keysym_event(bbc_keysym_state_t *state, uint32_t keysym, int down,
                      bbc_key_sink_t sink, void *context);

/* Release everything held, as when the viewer disconnects. */
void bbc_keysym_release_all(bbc_keysym_state_t *state, bbc_key_sink_t sink,
                            void *context);

#endif
