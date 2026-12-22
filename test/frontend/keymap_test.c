/* Unit tests for the USB keyboard to BBC matrix mapping. */
#include "bbc_keymap.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, ...)                                                  \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                   \
            printf(__VA_ARGS__);                                          \
            printf("\n");                                                 \
            failures++;                                                   \
        }                                                                 \
    } while (0)

typedef struct {
    int count;
    int key[16];
    int down[16];
} events_t;

static void record(void *context, int key, int down)
{
    events_t *e = context;

    if (e->count < 16) {
        e->key[e->count] = key;
        e->down[e->count] = down;
    }
    e->count++;
}

static void report(bbc_usb_keys_t *state, events_t *e, uint8_t modifiers,
                   uint8_t k0, uint8_t k1)
{
    uint8_t keys[6] = {k0, k1, 0, 0, 0, 0};

    memset(e, 0, sizeof(*e));
    bbc_keymap_usb_report(state, modifiers, keys, record, e);
}

static void test_mapping(void)
{
    CHECK(bbc_keymap_usb(0x04) == 0x41, "a");
    CHECK(bbc_keymap_usb(0x14) == 0x10, "q");
    CHECK(bbc_keymap_usb(0x1E) == 0x30, "1");
    CHECK(bbc_keymap_usb(0x27) == 0x27, "0");
    CHECK(bbc_keymap_usb(0x28) == 0x49, "return");
    CHECK(bbc_keymap_usb(0x29) == 0x70, "escape");
    CHECK(bbc_keymap_usb(0x3A) == 0x71, "f1");
    CHECK(bbc_keymap_usb(0x43) == 0x20, "f0 on F10");
    CHECK(bbc_keymap_usb(0x45) == BBC_KEY_BREAK, "break on F12");
    CHECK(bbc_keymap_usb(0x50) == 0x19, "cursor left");
    CHECK(bbc_keymap_usb(0x4D) == 0x69, "copy on End");
    CHECK(bbc_keymap_usb(0x64) == 0x78, "UK backslash");
    CHECK(bbc_keymap_usb(0x44) == BBC_KEY_NONE, "F11 unmapped");
    CHECK(bbc_keymap_usb(0x00) == BBC_KEY_NONE, "no key");
    CHECK(bbc_keymap_usb(0xE0) == BBC_KEY_NONE, "out of range");
}

static void test_report_changes(void)
{
    bbc_usb_keys_t state;
    events_t e;

    memset(&state, 0, sizeof(state));
    report(&state, &e, 0x02, 0x04, 0);
    CHECK(e.count == 2 && e.key[0] == 0x00 && e.down[0] == 1 &&
              e.key[1] == 0x41 && e.down[1] == 1,
          "shift then a pressed, got %d events", e.count);

    report(&state, &e, 0x02, 0x04, 0);
    CHECK(e.count == 0, "repeat report sends nothing");

    report(&state, &e, 0x22, 0x04, 0);
    CHECK(e.count == 0, "second shift is still SHIFT");

    report(&state, &e, 0x20, 0x05, 0);
    CHECK(e.count == 2 && e.key[0] == 0x41 && e.down[0] == 0 &&
              e.key[1] == 0x64 && e.down[1] == 1,
          "a released before b pressed, SHIFT held");

    report(&state, &e, 0x00, 0, 0);
    CHECK(e.count == 2 && e.key[0] == 0x64 && e.down[0] == 0 &&
              e.key[1] == 0x00 && e.down[1] == 0,
          "b then shift released");

    report(&state, &e, 0x00, 0x01, 0x01);
    CHECK(e.count == 0, "rollover report ignored");
}

static void test_held(void)
{
    bbc_usb_keys_t state;
    events_t e;

    memset(&state, 0, sizeof(state));
    report(&state, &e, 0x02, 0x45, 0x07);
    CHECK(e.count == 3 && e.key[1] == BBC_KEY_BREAK && e.key[2] == 0x32,
          "shift, break and d pressed");

    memset(&e, 0, sizeof(e));
    bbc_keymap_usb_held(&state, record, &e);
    CHECK(e.count == 2 && e.key[0] == 0x00 && e.key[1] == 0x32 &&
              e.down[0] == 1 && e.down[1] == 1,
          "held keys replayed without break");
}

int main(void)
{
    test_mapping();
    test_report_changes();
    test_held();
    if (failures != 0) {
        printf("%d keymap checks failed\n", failures);
        return 1;
    }
    printf("all keymap checks passed\n");
    return 0;
}
