#include "bbc_keyhold.h"

#include <string.h>

void bbc_keyhold_clear(bbc_keyhold_t *hold)
{
    memset(hold, 0, sizeof(*hold));
}

static int usage_in(const uint8_t keys[6], uint8_t usage)
{
    for (unsigned i = 0; i < 6u; i++) {
        if (keys[i] == usage) {
            return 1;
        }
    }
    return 0;
}

void bbc_keyhold_arm_usb(bbc_keyhold_t *hold, const uint8_t keys[6])
{
    for (unsigned i = 0; i < 6u; i++) {
        unsigned slot;

        if (keys[i] <= 1u || usage_in(hold->usages, keys[i])) {
            continue;
        }
        for (slot = 0; slot < BBC_KEYHOLD_MAX; slot++) {
            if (hold->usages[slot] == 0u) {
                hold->usages[slot] = keys[i];
                break;
            }
        }
    }
}

void bbc_keyhold_arm_keysym(bbc_keyhold_t *hold, uint32_t keysym)
{
    if (keysym == 0u) {
        return;
    }
    for (unsigned i = 0; i < BBC_KEYHOLD_MAX; i++) {
        if (hold->keysyms[i] == keysym) {
            return;
        }
    }
    for (unsigned i = 0; i < BBC_KEYHOLD_MAX; i++) {
        if (hold->keysyms[i] == 0u) {
            hold->keysyms[i] = keysym;
            return;
        }
    }
}

void bbc_keyhold_report(bbc_keyhold_t *hold, uint8_t keys[6])
{
    uint8_t seen[6];

    /* A rollover report says nothing about which keys were released. */
    if (keys[0] == 0x01u) {
        return;
    }
    memcpy(seen, keys, sizeof(seen));
    for (unsigned i = 0; i < BBC_KEYHOLD_MAX; i++) {
        uint8_t usage = hold->usages[i];

        if (usage == 0u) {
            continue;
        }
        if (!usage_in(seen, usage)) {
            hold->usages[i] = 0u;
            continue;
        }
        for (unsigned k = 0; k < 6u; k++) {
            if (keys[k] == usage) {
                keys[k] = 0u;
            }
        }
    }
}

int bbc_keyhold_keysym(bbc_keyhold_t *hold, uint32_t keysym, int down)
{
    if (keysym == 0u) {
        memset(hold->keysyms, 0, sizeof(hold->keysyms));
        return 0;
    }
    for (unsigned i = 0; i < BBC_KEYHOLD_MAX; i++) {
        if (hold->keysyms[i] == keysym) {
            if (!down) {
                hold->keysyms[i] = 0u;
            }
            return 1;
        }
    }
    return 0;
}
