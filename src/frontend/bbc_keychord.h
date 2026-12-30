#ifndef BBC_KEYCHORD_H
#define BBC_KEYCHORD_H

#include <stdint.h>

/* Ways to reach the menu from a keyboard with no F11: hold BREAK, or press
 * Alt+M. Alt+K shows the keyboard overlay.
 *
 * BREAK holds the machine while it is down. Letting go before
 * BBC_BREAK_HOLD_FIELDS fields reports a BREAK reset; holding it that long
 * reports that the menu should toggle, and the release that follows resets
 * nothing. Several keys (USB F12, USB Pause, viewer F12) may be BREAK at
 * once; the hold counts while any is down. */

#define BBC_BREAK_HOLD_FIELDS 100u /* 2 s at 50 Hz */

#define BBC_BREAK_SRC_USB 1u
#define BBC_BREAK_SRC_REMOTE 2u
#define BBC_BREAK_SRC_BRIDGE 4u
#define BBC_BREAK_SRC_CASE 8u

typedef enum {
    BBC_BREAK_NONE,
    BBC_BREAK_RESET, /* released short of the hold: do the BREAK reset */
    BBC_BREAK_MENU   /* held long enough: toggle the menu, no reset */
} bbc_break_event_t;

typedef struct {
    uint8_t down;     /* sources holding BREAK */
    uint8_t spent;    /* this press is used up: it resets nothing */
    uint16_t fields;  /* fields held so far */
    uint8_t m_held;   /* M was down in the last report */
    uint8_t m_hidden; /* M was part of Alt+M and is kept from the machine */
    uint8_t alt_keys; /* viewer Alt keys down */
    uint8_t rm_hidden; /* viewer M is part of Alt+M */
    uint8_t k_held;    /* K was down in the last report */
    uint8_t k_hidden;  /* K was part of Alt+K and is kept from the machine */
    uint8_t rk_hidden; /* viewer K is part of Alt+K */
    uint8_t rv_hidden; /* viewer V is part of Alt+V */
} bbc_keychord_t;

/* One source goes down or up. Returns RESET on the release that ends a short
 * press. */
bbc_break_event_t bbc_break_set(bbc_keychord_t *state, uint8_t source,
                                int down);

/* A source is gone (viewer disconnected): forget it without a reset. */
void bbc_break_drop(bbc_keychord_t *state, uint8_t source);

/* Once a field. Returns MENU when the hold is reached. */
bbc_break_event_t bbc_break_tick(bbc_keychord_t *state);

/* BREAK is down and not yet used up: the machine stands still. */
int bbc_break_holding(const bbc_keychord_t *state);

/* The menu opened or closed by another route: whatever BREAK press is under
 * way does nothing more. */
void bbc_break_clear(bbc_keychord_t *state);

/* A USB report, with Alt+M taken out. Writes the keys to pass on (M is
 * removed while it is part of the chord) and returns 1 on the press of M
 * with either Alt down. */
int bbc_chord_alt_m(bbc_keychord_t *state, uint8_t modifiers,
                    const uint8_t keys[6], uint8_t out[6]);

/* The same for Alt+K, which shows the keyboard overlay on a keyboard with no
 * Scroll Lock. Run on the report alt_m returned. */
int bbc_chord_alt_k(bbc_keychord_t *state, uint8_t modifiers,
                    const uint8_t keys[6], uint8_t out[6]);

/* A viewer key by keysym. Returns BBC_CHORD_PASS to send it on,
 * BBC_CHORD_TOGGLE on the press of M with Alt down, BBC_CHORD_KEYBOARD on K
 * with Alt down, BBC_CHORD_PASTE on V with Alt down, and BBC_CHORD_SWALLOW
 * for their repeats and release. */
#define BBC_CHORD_PASS 0
#define BBC_CHORD_TOGGLE 1
#define BBC_CHORD_SWALLOW 2
#define BBC_CHORD_KEYBOARD 3
#define BBC_CHORD_PASTE 4
int bbc_chord_remote(bbc_keychord_t *state, uint32_t keysym, int down);

/* The viewer went away: forget its Alt and M. */
void bbc_chord_remote_reset(bbc_keychord_t *state);

#endif
