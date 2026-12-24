#include "bbc_kbdlay.h"

#include "bbc_keymap.h"

#include <string.h>

#define KEY_SHIFT 0x00
#define KEY_CTRL 0x01

static const bbc_kbdlay_key_t layout[] = {
    {0x20, 0, 0, 5, "f0"},
    {0x71, 5, 0, 5, "f1"},
    {0x72, 10, 0, 5, "f2"},
    {0x73, 15, 0, 5, "f3"},
    {0x14, 20, 0, 5, "f4"},
    {0x74, 25, 0, 5, "f5"},
    {0x75, 30, 0, 5, "f6"},
    {0x16, 35, 0, 5, "f7"},
    {0x76, 40, 0, 5, "f8"},
    {0x77, 45, 0, 5, "f9"},
    {0x100, 50, 0, 6, "BREAK"},
    {0x70, 0, 1, 5, "ESC"},
    {0x30, 5, 1, 5, "1"},
    {0x31, 10, 1, 5, "2"},
    {0x11, 15, 1, 5, "3"},
    {0x12, 20, 1, 5, "4"},
    {0x13, 25, 1, 5, "5"},
    {0x34, 30, 1, 5, "6"},
    {0x24, 35, 1, 5, "7"},
    {0x15, 40, 1, 5, "8"},
    {0x26, 45, 1, 5, "9"},
    {0x27, 50, 1, 5, "0"},
    {0x17, 55, 1, 5, "-"},
    {0x18, 60, 1, 5, "^"},
    {0x78, 65, 1, 5, "\\"},
    {0x19, 70, 1, 5, "<"},
    {0x79, 75, 1, 5, ">"},
    {0x60, 0, 2, 5, "TAB"},
    {0x10, 5, 2, 5, "Q"},
    {0x21, 10, 2, 5, "W"},
    {0x22, 15, 2, 5, "E"},
    {0x33, 20, 2, 5, "R"},
    {0x23, 25, 2, 5, "T"},
    {0x44, 30, 2, 5, "Y"},
    {0x35, 35, 2, 5, "U"},
    {0x25, 40, 2, 5, "I"},
    {0x36, 45, 2, 5, "O"},
    {0x37, 50, 2, 5, "P"},
    {0x47, 55, 2, 5, "@"},
    {0x38, 60, 2, 5, "["},
    {0x28, 65, 2, 5, "_"},
    {0x39, 70, 2, 5, "UP"},
    {0x29, 75, 2, 5, "DN"},
    {0x40, 0, 3, 5, "CAPS"},
    {0x01, 5, 3, 5, "CTRL"},
    {0x41, 10, 3, 5, "A"},
    {0x51, 15, 3, 5, "S"},
    {0x32, 20, 3, 5, "D"},
    {0x43, 25, 3, 5, "F"},
    {0x53, 30, 3, 5, "G"},
    {0x54, 35, 3, 5, "H"},
    {0x45, 40, 3, 5, "J"},
    {0x46, 45, 3, 5, "K"},
    {0x56, 50, 3, 5, "L"},
    {0x57, 55, 3, 5, ";"},
    {0x48, 60, 3, 5, ":"},
    {0x58, 65, 3, 5, "]"},
    {0x49, 70, 3, 5, "RET"},
    {0x50, 0, 4, 5, "SLCK"},
    {0x00, 5, 4, 5, "SHFT"},
    {0x61, 10, 4, 5, "Z"},
    {0x42, 15, 4, 5, "X"},
    {0x52, 20, 4, 5, "C"},
    {0x63, 25, 4, 5, "V"},
    {0x64, 30, 4, 5, "B"},
    {0x55, 35, 4, 5, "N"},
    {0x65, 40, 4, 5, "M"},
    {0x66, 45, 4, 5, ","},
    {0x67, 50, 4, 5, "."},
    {0x68, 55, 4, 5, "/"},
    {0x59, 60, 4, 5, "DEL"},
    {0x69, 65, 4, 5, "COPY"},
    {0x62, 20, 5, 24, "SPACE"},
};

static const char *const letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";

const bbc_kbdlay_key_t *bbc_kbdlay_keys(unsigned *count)
{
    *count = (unsigned)(sizeof(layout) / sizeof(layout[0]));
    return layout;
}

const char *bbc_kbdlay_usage_name(unsigned usage)
{
    static char name[2][4];
    static unsigned flip;
    static const char *const fixed[] = {
        [0x28] = "Ent", [0x29] = "Esc", [0x2A] = "Bksp", [0x2B] = "Tab",
        [0x2C] = "Space", [0x2D] = "-", [0x2E] = "=", [0x2F] = "[",
        [0x30] = "]", [0x31] = "\\", [0x32] = "#", [0x33] = ";",
        [0x34] = "'", [0x35] = "`", [0x36] = ",", [0x37] = ".",
        [0x38] = "/", [0x39] = "Caps", [0x45] = "F12", [0x48] = "Paus",
        [0x4C] = "Del", [0x4D] = "End", [0x4F] = "Rght", [0x50] = "Left",
        [0x51] = "Down", [0x52] = "Up", [0x64] = "\\",
    };
    char *out = name[flip++ & 1u];

    if (usage >= 0x04u && usage <= 0x1Du) {
        out[0] = letters[usage - 0x04u];
        out[1] = 0;
        return out;
    }
    if (usage >= 0x1Eu && usage <= 0x27u) {
        out[0] = usage == 0x27u ? '0' : (char)('1' + (usage - 0x1Eu));
        out[1] = 0;
        return out;
    }
    if (usage >= 0x3Au && usage <= 0x43u) {
        /* F1 to F10 */
        unsigned n = usage - 0x39u;

        out[0] = 'F';
        if (n < 10u) {
            out[1] = (char)('0' + n);
            out[2] = 0;
        } else {
            out[1] = '1';
            out[2] = '0';
            out[3] = 0;
        }
        return out;
    }
    if (usage < sizeof(fixed) / sizeof(fixed[0])) {
        return fixed[usage];
    }
    return NULL;
}

const char *bbc_kbdlay_pc_label(int ikn)
{
    if (ikn == KEY_SHIFT) {
        return "Shft";
    }
    if (ikn == KEY_CTRL) {
        return "Ctrl";
    }
    for (unsigned usage = 0x04u; usage <= 0x64u; usage++) {
        if (bbc_keymap_usb((uint8_t)usage) == ikn) {
            return bbc_kbdlay_usage_name(usage);
        }
    }
    return NULL;
}

static void put(char text[BBC_KBDLAY_ROWS][BBC_KBDLAY_COLS + 1], unsigned row,
                unsigned x, unsigned w, const char *s)
{
    for (unsigned i = 0; i < w && s[i] != 0 && x + i < BBC_KBDLAY_COLS; i++) {
        text[row][x + i] = s[i];
    }
}

void bbc_kbdlay_render(char text[BBC_KBDLAY_ROWS][BBC_KBDLAY_COLS + 1],
                       int (*has)(int ikn), const char *title)
{
    for (unsigned r = 0; r < BBC_KBDLAY_ROWS; r++) {
        memset(text[r], ' ', BBC_KBDLAY_COLS);
        text[r][BBC_KBDLAY_COLS] = 0;
    }
    put(text, 0, 2, BBC_KBDLAY_COLS - 2u, title);
    for (unsigned i = 0; i < sizeof(layout) / sizeof(layout[0]); i++) {
        const bbc_kbdlay_key_t *k = &layout[i];
        const char *pc = bbc_kbdlay_pc_label(k->ikn);
        unsigned row = 3u + 4u * k->row;

        if (has != NULL && !has(k->ikn)) {
            continue;
        }
        put(text, row, k->x, k->w - 1u, k->legend);
        put(text, row + 1u, k->x, k->w - 1u, pc != NULL ? pc : "-");
    }
    put(text, 28, 2, BBC_KBDLAY_COLS - 2u,
        "Top: key on the machine. Below: the PC key that presses it.");
    put(text, 29, 2, BBC_KBDLAY_COLS - 2u, "Press any key to close.");
}
