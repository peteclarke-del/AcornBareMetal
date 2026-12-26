/* The PC keyboard overlay shows every key the key map sends, once. */
#include "bbc_pckbd.h"

#include "bbc_hotkey.h"
#include "bbc_keymap.h"
#include "elk_keys.h"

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

static int elk_has(int ikn)
{
    return elk_key_from_bbc_ikn(ikn) != ELK_KEY_NONE;
}

static unsigned usage_count(bbc_pckbd_variant_t v, unsigned usage)
{
    unsigned n;
    unsigned found = 0;
    const bbc_pckbd_key_t *k = bbc_pckbd_keys(v, &n);

    for (unsigned i = 0; i < n; i++) {
        found += k[i].usage == usage;
    }
    return found;
}

/* Every machine key the USB map can send is on some key of the layout. */
static void check_reach(bbc_pckbd_variant_t v, int (*has)(int ikn))
{
    unsigned n;
    const bbc_pckbd_key_t *k = bbc_pckbd_keys(v, &n);

    for (unsigned usage = 0; usage < 256u; usage++) {
        int ikn = bbc_keymap_usb((uint8_t)usage);
        int shown = 0;

        if (ikn == BBC_KEY_NONE || (has != NULL && !has(ikn))) {
            continue;
        }
        /* Only the UK # key sends the BBC ] key; an ANSI board has none. */
        if (v == BBC_PCKBD_ANSI && usage == 0x32u) {
            continue;
        }
        for (unsigned i = 0; i < n; i++) {
            const char *f = bbc_pckbd_function(k[i].usage, has);

            if (f != NULL && bbc_keymap_usb((uint8_t)k[i].usage) == ikn) {
                shown = 1;
            }
        }
        if (!shown) {
            printf("usage 0x%02X (key 0x%X) not shown\n", usage, ikn);
        }
        CHECK(shown);
    }
}

static void check_layout(bbc_pckbd_variant_t v)
{
    unsigned n;
    const bbc_pckbd_key_t *k = bbc_pckbd_keys(v, &n);

    for (unsigned i = 0; i < n; i++) {
        CHECK(usage_count(v, k[i].usage) == 1u);
        CHECK(k[i].x + k[i].w <= BBC_PCKBD_COLS);
        CHECK(k[i].row <= 5u);
        for (unsigned j = i + 1u; j < n; j++) {
            if (k[i].row == k[j].row) {
                CHECK(k[i].x + k[i].w <= k[j].x ||
                      k[j].x + k[j].w <= k[i].x);
            }
        }
    }
    for (unsigned h = 0; h < BBC_HOTKEY_COUNT; h++) {
        if (!bbc_hotkeys[h].alt) {
            CHECK(usage_count(v, bbc_hotkeys[h].usage) == 1u);
        }
    }
    check_reach(v, NULL);
    check_reach(v, elk_has);
    CHECK(usage_count(v, BBC_PCKBD_LSHIFT) == 1u);
    CHECK(usage_count(v, BBC_PCKBD_RSHIFT) == 1u);
    CHECK(usage_count(v, BBC_PCKBD_LCTRL) == 1u);
}

static void test_variants(void)
{
    CHECK(usage_count(BBC_PCKBD_ISO, 0x32) == 1u);
    CHECK(usage_count(BBC_PCKBD_ISO, 0x64) == 1u);
    CHECK(usage_count(BBC_PCKBD_ISO, 0x31) == 0u);
    CHECK(usage_count(BBC_PCKBD_ANSI, 0x31) == 1u);
    CHECK(usage_count(BBC_PCKBD_ANSI, 0x32) == 0u);
    CHECK(usage_count(BBC_PCKBD_ANSI, 0x64) == 0u);
    /* Both reach the one BBC backslash key. */
    CHECK(bbc_keymap_usb(0x31) == bbc_keymap_usb(0x64));
}

static void test_function(void)
{
    CHECK(strcmp(bbc_pckbd_function(0x04, NULL), "A") == 0);
    CHECK(strcmp(bbc_pckbd_function(0x45, NULL), "BREAK") == 0);
    CHECK(strcmp(bbc_pckbd_function(0x48, NULL), "BREAK") == 0);
    CHECK(strcmp(bbc_pckbd_function(BBC_PCKBD_RSHIFT, NULL), "SHFT") == 0);
    CHECK(strcmp(bbc_pckbd_function(BBC_PCKBD_LCTRL, NULL), "CTRL") == 0);
    CHECK(bbc_pckbd_function(0x46, NULL) == NULL);
    /* The Electron has no f0 to f9 on F1 to F10. */
    CHECK(bbc_pckbd_function(0x3A, NULL) != NULL);
    CHECK(bbc_pckbd_function(0x3A, elk_has) == NULL);
}

static void test_variant_detect(void)
{
    uint8_t seen = 0;
    const uint8_t none[6] = {0};
    const uint8_t us[6] = {0x31, 0, 0, 0, 0, 0};
    const uint8_t uk[6] = {0x64, 0, 0, 0, 0, 0};

    CHECK(bbc_pckbd_variant(&seen, none) == BBC_PCKBD_ISO);
    CHECK(bbc_pckbd_variant(&seen, us) == BBC_PCKBD_ANSI);
    CHECK(bbc_pckbd_variant(&seen, none) == BBC_PCKBD_ANSI);
    CHECK(bbc_pckbd_variant(&seen, uk) == BBC_PCKBD_ISO);
    CHECK(bbc_pckbd_variant(&seen, none) == BBC_PCKBD_ISO);
}

static void test_render(void)
{
    char text[BBC_PCKBD_ROWS][BBC_PCKBD_COLS + 1];
    uint8_t cell[BBC_PCKBD_ROWS][BBC_PCKBD_COLS];

    bbc_pckbd_render(text, cell, BBC_PCKBD_ISO, NULL, "BBC keyboard");
    CHECK(strstr(text[0], "BBC keyboard") != NULL);
    for (unsigned r = 0; r < BBC_PCKBD_ROWS; r++) {
        CHECK(strlen(text[r]) == BBC_PCKBD_COLS);
    }
    /* The function key row: F12 is BREAK, F11 the menu. */
    CHECK(strstr(text[4], "BRK") != NULL && strstr(text[4], "Mnu") != NULL);
    CHECK(strstr(text[3], "F12") != NULL);
    bbc_pckbd_render(text, cell, BBC_PCKBD_ANSI, elk_has, "Electron keyboard");
    CHECK(strstr(text[0], "Electron keyboard") != NULL);
}

int main(void)
{
    check_layout(BBC_PCKBD_ISO);
    check_layout(BBC_PCKBD_ANSI);
    test_variants();
    test_function();
    test_variant_detect();
    test_render();
    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("pckbd: all tests passed\n");
    return 0;
}
