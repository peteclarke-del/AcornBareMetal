#include "bbc_keychord.h"

#include "bbc_hotkey.h"

#include <string.h>

#define USAGE_M BBC_HOTKEY_USAGE_M
#define USAGE_K BBC_HOTKEY_USAGE_K
#define MOD_ALT 0x44u /* left and right Alt */

bbc_break_event_t bbc_break_set(bbc_keychord_t *state, uint8_t source,
                                int down)
{
    if (down) {
        if (state->down == 0u && !state->spent) {
            state->fields = 0u;
        }
        state->down |= source;
        return BBC_BREAK_NONE;
    }
    if ((state->down & source) == 0u) {
        return BBC_BREAK_NONE;
    }
    state->down &= (uint8_t)~source;
    if (state->down != 0u) {
        return BBC_BREAK_NONE;
    }
    if (state->spent) {
        state->spent = 0u;
        return BBC_BREAK_NONE;
    }
    return BBC_BREAK_RESET;
}

void bbc_break_drop(bbc_keychord_t *state, uint8_t source)
{
    state->down &= (uint8_t)~source;
    if (state->down == 0u) {
        state->spent = 0u;
        state->fields = 0u;
    }
}

bbc_break_event_t bbc_break_tick(bbc_keychord_t *state)
{
    if (state->down == 0u || state->spent) {
        return BBC_BREAK_NONE;
    }
    if (++state->fields < BBC_BREAK_HOLD_FIELDS) {
        return BBC_BREAK_NONE;
    }
    state->spent = 1u;
    return BBC_BREAK_MENU;
}

int bbc_break_holding(const bbc_keychord_t *state)
{
    return state->down != 0u && !state->spent;
}

void bbc_break_clear(bbc_keychord_t *state)
{
    state->fields = 0u;
    state->spent = state->down != 0u;
}

/* Alt with a letter: the press fires once, and the letter is kept from the
 * machine until released. */
static int alt_letter(uint8_t usage, uint8_t *held, uint8_t *hidden,
                      uint8_t modifiers, const uint8_t keys[6], uint8_t out[6])
{
    int down = 0;
    int fired = 0;

    for (unsigned i = 0; i < 6u; i++) {
        down |= keys[i] == usage;
    }
    if (down && !*held && (modifiers & MOD_ALT) != 0u) {
        *hidden = 1u;
        fired = 1;
    }
    if (!down) {
        *hidden = 0u;
    }
    *held = (uint8_t)down;
    memmove(out, keys, 6u);
    if (*hidden) {
        for (unsigned i = 0; i < 6u; i++) {
            if (out[i] == usage) {
                out[i] = 0u;
            }
        }
    }
    return fired;
}

int bbc_chord_alt_m(bbc_keychord_t *state, uint8_t modifiers,
                    const uint8_t keys[6], uint8_t out[6])
{
    return alt_letter(USAGE_M, &state->m_held, &state->m_hidden, modifiers,
                      keys, out);
}

int bbc_chord_alt_k(bbc_keychord_t *state, uint8_t modifiers,
                    const uint8_t keys[6], uint8_t out[6])
{
    return alt_letter(USAGE_K, &state->k_held, &state->k_hidden, modifiers,
                      keys, out);
}

int bbc_chord_remote(bbc_keychord_t *state, uint32_t keysym, int down)
{
    uint8_t *hidden;
    int result;

    if (keysym == 0xFFE9u || keysym == 0xFFEAu) {
        uint8_t bit = keysym == 0xFFE9u ? 1u : 2u;

        state->alt_keys = (uint8_t)(down ? state->alt_keys | bit
                                         : state->alt_keys & ~bit);
        return BBC_CHORD_PASS;
    }
    if (keysym == 'm' || keysym == 'M') {
        hidden = &state->rm_hidden;
        result = BBC_CHORD_TOGGLE;
    } else if (keysym == 'k' || keysym == 'K') {
        hidden = &state->rk_hidden;
        result = BBC_CHORD_KEYBOARD;
    } else if (keysym == 'v' || keysym == 'V') {
        hidden = &state->rv_hidden;
        result = BBC_CHORD_PASTE;
    } else {
        return BBC_CHORD_PASS;
    }
    if (!down) {
        if (!*hidden) {
            return BBC_CHORD_PASS;
        }
        *hidden = 0u;
        return BBC_CHORD_SWALLOW;
    }
    if (*hidden) {
        return BBC_CHORD_SWALLOW;
    }
    if (state->alt_keys != 0u) {
        *hidden = 1u;
        return result;
    }
    return BBC_CHORD_PASS;
}

void bbc_chord_remote_reset(bbc_keychord_t *state)
{
    state->alt_keys = 0u;
    state->rm_hidden = 0u;
    state->rk_hidden = 0u;
}
