/* Unit tests for the held closing key. */
#include "bbc_keyhold.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

int main(void)
{
    bbc_keyhold_t h;
    uint8_t held[6] = {0x29, 0, 0, 0, 0, 0};
    uint8_t keys[6];

    bbc_keyhold_clear(&h);
    memcpy(keys, held, 6);
    bbc_keyhold_report(&h, keys);
    CHECK(keys[0] == 0x29u); /* nothing armed: passes */

    bbc_keyhold_arm_usb(&h, held);
    memcpy(keys, held, 6);
    keys[1] = 0x04;
    bbc_keyhold_report(&h, keys);
    CHECK(keys[0] == 0u && keys[1] == 0x04u); /* held key stripped */

    memcpy(keys, (uint8_t[6]){0x29}, 6);
    bbc_keyhold_report(&h, keys);
    CHECK(keys[0] == 0u); /* still down */

    memcpy(keys, (uint8_t[6]){0x04}, 6);
    bbc_keyhold_report(&h, keys);
    CHECK(keys[0] == 0x04u); /* released */
    memcpy(keys, (uint8_t[6]){0x29}, 6);
    bbc_keyhold_report(&h, keys);
    CHECK(keys[0] == 0x29u); /* pressed again: passes */

    /* Rollover and empty slots are not armed. */
    bbc_keyhold_clear(&h);
    bbc_keyhold_arm_usb(&h, (uint8_t[6]){1, 1, 1, 1, 1, 1});
    memcpy(keys, (uint8_t[6]){0x01}, 6);
    bbc_keyhold_report(&h, keys);
    CHECK(keys[0] == 0x01u);

    /* A rollover report does not release a hold. */
    bbc_keyhold_clear(&h);
    bbc_keyhold_arm_usb(&h, held);
    memcpy(keys, (uint8_t[6]){1, 1, 1, 1, 1, 1}, 6);
    bbc_keyhold_report(&h, keys);
    memcpy(keys, held, 6);
    bbc_keyhold_report(&h, keys);
    CHECK(keys[0] == 0u); /* still held after the rollover */

    /* Keysyms: repeats and the release are swallowed once. */
    bbc_keyhold_clear(&h);
    bbc_keyhold_arm_keysym(&h, 0xff1bu);
    bbc_keyhold_arm_keysym(&h, 0xff1bu);
    bbc_keyhold_arm_keysym(&h, 0u);
    CHECK(bbc_keyhold_keysym(&h, 0xff1bu, 1) == 1);
    CHECK(bbc_keyhold_keysym(&h, 0x61u, 1) == 0);
    CHECK(bbc_keyhold_keysym(&h, 0xff1bu, 0) == 1);
    CHECK(bbc_keyhold_keysym(&h, 0xff1bu, 0) == 0);
    CHECK(bbc_keyhold_keysym(&h, 0xff1bu, 1) == 0);

    /* Release-all clears every hold. */
    bbc_keyhold_arm_keysym(&h, 0xffbeu);
    CHECK(bbc_keyhold_keysym(&h, 0u, 0) == 0);
    CHECK(bbc_keyhold_keysym(&h, 0xffbeu, 1) == 0);

    if (failures == 0) {
        printf("keyhold: all tests passed\n");
    }
    return failures != 0;
}
