/* Unit tests for the X11 keysym to BBC keyboard mapping. */
#include "bbc_keysym.h"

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

typedef struct {
    int count;
    int key[32];
    int down[32];
} events_t;

static void record(void *context, int key, int down)
{
    events_t *e = context;

    if (e->count < 32) {
        e->key[e->count] = key;
        e->down[e->count] = down;
    }
    e->count++;
}

static int bbc(uint32_t keysym, int *shift)
{
    return bbc_keysym_bbc(keysym, shift);
}

static void test_characters(void)
{
    int shift;

    /* Letters keep the user's shift and match the USB map's positions. */
    for (int i = 0; i < 26; i++) {
        CHECK(bbc((uint32_t)('a' + i), &shift) ==
                  bbc_keymap_usb((uint8_t)(0x04 + i)) && shift == -1);
        CHECK(bbc((uint32_t)('A' + i), &shift) ==
                  bbc_keymap_usb((uint8_t)(0x04 + i)) && shift == -1);
    }
    /* Digits are the unshifted keys, their symbols the shifted ones. */
    for (int i = 0; i < 10; i++) {
        uint8_t usage = (uint8_t)(i == 0 ? 0x27 : 0x1E + i - 1);

        CHECK(bbc((uint32_t)('0' + i), &shift) == bbc_keymap_usb(usage) &&
              shift == 0);
        CHECK(bbc((uint32_t)(0xFFB0 + i), &shift) == bbc_keymap_usb(usage) &&
              shift == 0);
    }
    CHECK(bbc('!', &shift) == bbc('1', &shift));
    CHECK(bbc('!', &shift) == 0x30 && shift == 1);
    CHECK(bbc('"', &shift) == 0x31 && shift == 1);
    CHECK(bbc('#', &shift) == 0x11 && shift == 1);
    CHECK(bbc('$', &shift) == 0x12 && shift == 1);
    CHECK(bbc('%', &shift) == 0x13 && shift == 1);
    CHECK(bbc('&', &shift) == 0x34 && shift == 1);
    CHECK(bbc('\'', &shift) == 0x24 && shift == 1);
    CHECK(bbc('(', &shift) == 0x15 && shift == 1);
    CHECK(bbc(')', &shift) == 0x26 && shift == 1);
    CHECK(bbc('-', &shift) == 0x17 && shift == 0);
    CHECK(bbc('=', &shift) == 0x17 && shift == 1);
    CHECK(bbc('^', &shift) == 0x18 && shift == 0);
    CHECK(bbc('~', &shift) == 0x18 && shift == 1);
    CHECK(bbc('\\', &shift) == 0x78 && shift == 0);
    CHECK(bbc('|', &shift) == 0x78 && shift == 1);
    CHECK(bbc('@', &shift) == 0x47 && shift == 0);
    CHECK(bbc('[', &shift) == 0x38 && shift == 0);
    CHECK(bbc('{', &shift) == 0x38 && shift == 1);
    CHECK(bbc('_', &shift) == 0x28 && shift == 0);
    CHECK(bbc('`', &shift) == 0x28 && shift == 1);
    CHECK(bbc(0xA3, &shift) == 0x28 && shift == 1);
    CHECK(bbc(';', &shift) == 0x57 && shift == 0);
    CHECK(bbc('+', &shift) == 0x57 && shift == 1);
    CHECK(bbc(':', &shift) == 0x48 && shift == 0);
    CHECK(bbc('*', &shift) == 0x48 && shift == 1);
    CHECK(bbc(']', &shift) == 0x58 && shift == 0);
    CHECK(bbc('}', &shift) == 0x58 && shift == 1);
    CHECK(bbc(',', &shift) == 0x66 && shift == 0);
    CHECK(bbc('<', &shift) == 0x66 && shift == 1);
    CHECK(bbc('.', &shift) == 0x67 && shift == 0);
    CHECK(bbc('>', &shift) == 0x67 && shift == 1);
    CHECK(bbc('/', &shift) == 0x68 && shift == 0);
    CHECK(bbc('?', &shift) == 0x68 && shift == 1);
    CHECK(bbc(' ', &shift) == 0x62 && shift == -1);
    CHECK(bbc(0xFFAB, &shift) == 0x57 && shift == 1);
    CHECK(bbc(0xFFAA, &shift) == 0x48 && shift == 1);
    CHECK(bbc(0xFFAD, &shift) == 0x17 && shift == 0);
    CHECK(bbc(0xFFAE, &shift) == 0x67 && shift == 0);
    CHECK(bbc(0xFFAF, &shift) == 0x68 && shift == 0);
    CHECK(bbc(0xFFBD, &shift) == 0x17 && shift == 1);
    CHECK(bbc(0x7F, &shift) == BBC_KEY_NONE);
    CHECK(bbc(0x20AC, &shift) == BBC_KEY_NONE);
}

static void test_special(void)
{
    int shift;

    CHECK(bbc(0xFF0D, &shift) == 0x49 && shift == -1);
    CHECK(bbc(0xFF8D, &shift) == 0x49);
    CHECK(bbc(0xFF08, &shift) == 0x59 && bbc(0xFFFF, &shift) == 0x59);
    CHECK(bbc(0xFF1B, &shift) == 0x70);
    CHECK(bbc(0xFF09, &shift) == 0x60);
    CHECK(bbc(0xFF51, &shift) == bbc_keymap_usb(0x50));
    CHECK(bbc(0xFF52, &shift) == bbc_keymap_usb(0x52));
    CHECK(bbc(0xFF53, &shift) == bbc_keymap_usb(0x4F));
    CHECK(bbc(0xFF54, &shift) == bbc_keymap_usb(0x51));
    for (int i = 0; i < 12; i++) {
        int want = bbc_keymap_usb((uint8_t)(0x3A + i));

        CHECK(bbc((uint32_t)(0xFFBE + i), &shift) ==
              (i == 10 ? BBC_KEY_NONE : want));
    }
    CHECK(bbc(0xFFC8, &shift) == BBC_KEY_NONE);
    CHECK(bbc(0xFFC7, &shift) == 0x20);
    CHECK(bbc(0xFFC9, &shift) == BBC_KEY_BREAK);
    CHECK(bbc(0xFF13, &shift) == BBC_KEY_BREAK);
    CHECK(bbc(0xFF57, &shift) == 0x69);
    CHECK(bbc(0xFFE1, &shift) == 0 && bbc(0xFFE2, &shift) == 0);
    CHECK(bbc(0xFFE3, &shift) == 1 && bbc(0xFFE4, &shift) == 1);
    CHECK(bbc(0xFFE5, &shift) == 0x40);
}

static void test_usb(void)
{
    CHECK(bbc_keysym_usb('a') == 0x04 && bbc_keysym_usb('Z') == 0x1D);
    CHECK(bbc_keysym_usb('1') == 0x1E && bbc_keysym_usb('9') == 0x26);
    CHECK(bbc_keysym_usb('0') == 0x27 && bbc_keysym_usb(0xFFB0) == 0x27);
    CHECK(bbc_keysym_usb(0xFF0D) == 0x28 && bbc_keysym_usb(0xFF1B) == 0x29);
    CHECK(bbc_keysym_usb(0xFF08) == 0x2A && bbc_keysym_usb(0xFF09) == 0x2B);
    CHECK(bbc_keysym_usb(' ') == 0x2C && bbc_keysym_usb(0xFFFF) == 0x4C);
    CHECK(bbc_keysym_usb(0xFF50) == 0x4A && bbc_keysym_usb(0xFF57) == 0x4D);
    CHECK(bbc_keysym_usb(0xFF55) == 0x4B && bbc_keysym_usb(0xFF56) == 0x4E);
    CHECK(bbc_keysym_usb(0xFF53) == 0x4F && bbc_keysym_usb(0xFF51) == 0x50);
    CHECK(bbc_keysym_usb(0xFF54) == 0x51 && bbc_keysym_usb(0xFF52) == 0x52);
    CHECK(bbc_keysym_usb(0xFFBE) == 0x3A && bbc_keysym_usb(0xFFC8) == 0x44);
    CHECK(bbc_keysym_usb(0xFFC9) == 0x45);
    CHECK(bbc_keysym_usb('!') == 0 && bbc_keysym_usb(0xFFE1) == 0);
}

static void test_events(void)
{
    bbc_keysym_state_t s;
    events_t e;

    /* A plain key. */
    memset(&s, 0, sizeof(s));
    memset(&e, 0, sizeof(e));
    bbc_keysym_event(&s, 'a', 1, record, &e);
    bbc_keysym_event(&s, 'a', 0, record, &e);
    CHECK(e.count == 2 && e.key[0] == 0x41 && e.down[0] == 1 &&
          e.key[1] == 0x41 && e.down[1] == 0);

    /* '"' needs SHIFT: pressed first, key, key up, SHIFT up. */
    memset(&e, 0, sizeof(e));
    bbc_keysym_event(&s, '"', 1, record, &e);
    bbc_keysym_event(&s, '"', 0, record, &e);
    CHECK(e.count == 4);
    CHECK(e.key[0] == 0 && e.down[0] == 1 && e.key[1] == 0x31 &&
          e.down[1] == 1);
    CHECK(e.key[2] == 0x31 && e.down[2] == 0 && e.key[3] == 0 &&
          e.down[3] == 0);

    /* Pressed as '"', released as '2'. */
    memset(&e, 0, sizeof(e));
    bbc_keysym_event(&s, '"', 1, record, &e);
    bbc_keysym_event(&s, '2', 0, record, &e);
    CHECK(e.count == 4 && e.key[2] == 0x31 && e.down[2] == 0 &&
          e.key[3] == 0 && e.down[3] == 0);
    CHECK(s.count == 0 && s.bbc_shift == 0);

    /* Auto repeat does not repeat the press. */
    memset(&e, 0, sizeof(e));
    bbc_keysym_event(&s, 'b', 1, record, &e);
    bbc_keysym_event(&s, 'b', 1, record, &e);
    CHECK(e.count == 1);
    bbc_keysym_event(&s, 'b', 0, record, &e);
    bbc_keysym_event(&s, 'b', 0, record, &e);
    CHECK(e.count == 2);

    /* The user's Shift is held: '2' needs it up, then back. */
    memset(&e, 0, sizeof(e));
    bbc_keysym_event(&s, 0xFFE1, 1, record, &e);
    CHECK(e.count == 1 && e.key[0] == 0 && e.down[0] == 1);
    bbc_keysym_event(&s, '2', 1, record, &e);
    CHECK(e.count == 3 && e.key[1] == 0 && e.down[1] == 0 &&
          e.key[2] == 0x31 && e.down[2] == 1);
    bbc_keysym_event(&s, '2', 0, record, &e);
    CHECK(e.count == 5 && e.key[3] == 0x31 && e.down[3] == 0 &&
          e.key[4] == 0 && e.down[4] == 1);
    /* With Shift down, '"' needs no change; a letter keeps it. */
    bbc_keysym_event(&s, '"', 1, record, &e);
    bbc_keysym_event(&s, '"', 0, record, &e);
    bbc_keysym_event(&s, 'A', 1, record, &e);
    CHECK(e.count == 8);
    bbc_keysym_event(&s, 'A', 0, record, &e);
    bbc_keysym_event(&s, 0xFFE1, 0, record, &e);
    CHECK(e.count == 10 && e.key[9] == 0 && e.down[9] == 0);

    /* Shift let go while a forcing key is still down: it stays until the
     * key goes up. */
    memset(&e, 0, sizeof(e));
    bbc_keysym_event(&s, 0xFFE2, 1, record, &e);
    bbc_keysym_event(&s, '2', 1, record, &e);
    bbc_keysym_event(&s, 0xFFE2, 0, record, &e);
    CHECK(e.count == 3);
    bbc_keysym_event(&s, '2', 0, record, &e);
    CHECK(e.count == 4 && s.bbc_shift == 0);

    /* Function keys and the menu hotkey. */
    memset(&e, 0, sizeof(e));
    bbc_keysym_event(&s, 0xFFC9, 1, record, &e);
    bbc_keysym_event(&s, 0xFFC9, 0, record, &e);
    bbc_keysym_event(&s, 0xFFC8, 1, record, &e);
    CHECK(e.count == 2 && e.key[0] == BBC_KEY_BREAK);

    /* Disconnect with keys and Shift down. */
    memset(&e, 0, sizeof(e));
    bbc_keysym_event(&s, 0xFFE3, 1, record, &e);
    bbc_keysym_event(&s, '"', 1, record, &e);
    CHECK(s.bbc_shift == 1);
    memset(&e, 0, sizeof(e));
    bbc_keysym_release_all(&s, record, &e);
    CHECK(e.count == 3 && e.down[0] == 0 && e.down[1] == 0 &&
          e.key[2] == 0 && e.down[2] == 0);
    CHECK(s.count == 0 && s.shift_keys == 0 && s.bbc_shift == 0);
    memset(&e, 0, sizeof(e));
    bbc_keysym_release_all(&s, record, &e);
    CHECK(e.count == 0);

    /* More than eight held keys: the extra are ignored. */
    memset(&e, 0, sizeof(e));
    for (int i = 0; i < 10; i++) {
        bbc_keysym_event(&s, (uint32_t)('a' + i), 1, record, &e);
    }
    CHECK(e.count == BBC_KEYSYM_HELD);
    bbc_keysym_release_all(&s, record, &e);
    CHECK(e.count == 2 * BBC_KEYSYM_HELD);
}

int main(void)
{
    test_characters();
    test_special();
    test_usb();
    test_events();
    if (failures != 0) {
        printf("keysym: %d failures\n", failures);
        return 1;
    }
    printf("keysym: all tests passed\n");
    return 0;
}
