#ifndef BBC_KEYHOLD_H
#define BBC_KEYHOLD_H

#include <stdint.h>

/* The key that closes the menu or the keyboard overlay is still down when
 * the machine takes over. It is held back until it has been released, so
 * the machine sees neither its press, its repeats nor its release. */

#define BBC_KEYHOLD_MAX 8u

typedef struct {
    uint8_t usages[BBC_KEYHOLD_MAX];
    uint32_t keysyms[BBC_KEYHOLD_MAX];
} bbc_keyhold_t;

void bbc_keyhold_clear(bbc_keyhold_t *hold);

/* Hold the USB usages down in a report (empty slots and rollover are
 * ignored) and a viewer keysym (0 is ignored). */
void bbc_keyhold_arm_usb(bbc_keyhold_t *hold, const uint8_t keys[6]);
void bbc_keyhold_arm_keysym(bbc_keyhold_t *hold, uint32_t keysym);

/* Remove held usages from a report; a usage not in the report any more is
 * released from the hold. */
void bbc_keyhold_report(bbc_keyhold_t *hold, uint8_t keys[6]);

/* Returns 1 when the event belongs to a held key and is swallowed. A
 * release ends the hold. */
int bbc_keyhold_keysym(bbc_keyhold_t *hold, uint32_t keysym, int down);

#endif
