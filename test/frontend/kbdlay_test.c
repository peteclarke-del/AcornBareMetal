/* The keyboard overlay layout agrees with the PC key map. */
#include "bbc_kbdlay.h"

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

static int in_layout(int ikn)
{
    unsigned n;
    const bbc_kbdlay_key_t *k = bbc_kbdlay_keys(&n);

    for (unsigned i = 0; i < n; i++) {
        if (k[i].ikn == ikn) {
            return 1;
        }
    }
    return 0;
}

static int elk_has(int ikn)
{
    return elk_key_from_bbc_ikn(ikn) != ELK_KEY_NONE;
}

int main(void)
{
    unsigned n;
    const bbc_kbdlay_key_t *k = bbc_kbdlay_keys(&n);
    char text[BBC_KBDLAY_ROWS][BBC_KBDLAY_COLS + 1];
    int elk_cells = 0;

    /* Every cell fits the grid, is unique, and has a PC key unless it is
     * the one key the PC has no key for. */
    for (unsigned i = 0; i < n; i++) {
        CHECK(k[i].x + k[i].w <= BBC_KBDLAY_COLS);
        CHECK(strlen(k[i].legend) < k[i].w);
        CHECK(3u + 4u * k[i].row + 1u < 28u);
        for (unsigned j = i + 1; j < n; j++) {
            CHECK(k[i].ikn != k[j].ikn);
        }
        if (k[i].ikn == 0x50) {
            CHECK(bbc_kbdlay_pc_label(k[i].ikn) == NULL);
        } else {
            CHECK(bbc_kbdlay_pc_label(k[i].ikn) != NULL);
        }
        if (bbc_kbdlay_pc_label(k[i].ikn) != NULL) {
            CHECK(strlen(bbc_kbdlay_pc_label(k[i].ikn)) < k[i].w);
        }
        elk_cells += elk_has(k[i].ikn);
    }

    /* Every key the USB map sends is on the layout and has a name. */
    for (unsigned usage = 0x04u; usage <= 0x64u; usage++) {
        int ikn = bbc_keymap_usb((uint8_t)usage);

        if (ikn != BBC_KEY_NONE) {
            CHECK(in_layout(ikn));
            CHECK(bbc_kbdlay_usage_name(usage) != NULL);
        }
    }

    CHECK(strcmp(bbc_kbdlay_pc_label(0x10), "Q") == 0);
    CHECK(strcmp(bbc_kbdlay_pc_label(0x20), "F10") == 0);
    CHECK(strcmp(bbc_kbdlay_pc_label(0x100), "F12") == 0);
    CHECK(strcmp(bbc_kbdlay_pc_label(0x59), "Bksp") == 0);

    /* The Electron keeps its letters, digits and RETURN, and loses f keys. */
    CHECK(elk_has(0x10) && elk_has(0x49) && !elk_has(0x71));
    CHECK(elk_cells > 40 && elk_cells < (int)n);

    bbc_kbdlay_render(text, NULL, "Title");
    CHECK(strncmp(&text[0][2], "Title", 5) == 0);
    CHECK(strncmp(&text[3 + 4 * 2][0], "TAB", 3) == 0);
    CHECK(strncmp(&text[4 + 4 * 2][0], "Tab", 3) == 0);
    for (int r = 0; r < BBC_KBDLAY_ROWS; r++) {
        CHECK(strlen(text[r]) == BBC_KBDLAY_COLS);
    }
    bbc_kbdlay_render(text, elk_has, "");
    CHECK(text[3 + 4 * 2][0] == ' ');

    if (failures == 0) {
        printf("kbdlay: ok\n");
    }
    return failures != 0;
}
