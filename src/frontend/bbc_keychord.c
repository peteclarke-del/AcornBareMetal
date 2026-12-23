#include "bbc_keychord.h"

#include <string.h>

#define USAGE_M 0x10u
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

int bbc_chord_alt_m(bbc_keychord_t *state, uint8_t modifiers,
                    const uint8_t keys[6], uint8_t out[6])
{
    int m = 0;
    int fired = 0;

    for (unsigned i = 0; i < 6u; i++) {
        m |= keys[i] == USAGE_M;
    }
    if (m && !state->m_held && (modifiers & MOD_ALT) != 0u) {
        state->m_hidden = 1u;
        fired = 1;
    }
    if (!m) {
        state->m_hidden = 0u;
    }
    state->m_held = (uint8_t)m;
    memmove(out, keys, 6u);
    if (state->m_hidden) {
        for (unsigned i = 0; i < 6u; i++) {
            if (out[i] == USAGE_M) {
                out[i] = 0u;
            }
        }
    }
    return fired;
}

int bbc_chord_remote(bbc_keychord_t *state, uint32_t keysym, int down)
{
    if (keysym == 0xFFE9u || keysym == 0xFFEAu) {
        uint8_t bit = keysym == 0xFFE9u ? 1u : 2u;

        state->alt_keys = (uint8_t)(down ? state->alt_keys | bit
                                         : state->alt_keys & ~bit);
        return BBC_CHORD_PASS;
    }
    if (keysym != 'm' && keysym != 'M') {
        return BBC_CHORD_PASS;
    }
    if (!down) {
        if (!state->rm_hidden) {
            return BBC_CHORD_PASS;
        }
        state->rm_hidden = 0u;
        return BBC_CHORD_SWALLOW;
    }
    if (state->rm_hidden) {
        return BBC_CHORD_SWALLOW;
    }
    if (state->alt_keys != 0u) {
        state->rm_hidden = 1u;
        return BBC_CHORD_TOGGLE;
    }
    return BBC_CHORD_PASS;
}

void bbc_chord_remote_reset(bbc_keychord_t *state)
{
    state->alt_keys = 0u;
    state->rm_hidden = 0u;
}
