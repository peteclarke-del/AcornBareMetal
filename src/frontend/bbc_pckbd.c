#include "bbc_pckbd.h"

#include "bbc_hotkey.h"
#include "bbc_keymap.h"
#include "bbc_menu.h"

#include <string.h>

#define IKN_SHIFT 0x00
#define IKN_CTRL 0x01
#define USAGE_US_BACKSLASH 0x31u
#define USAGE_HASH 0x32u
#define USAGE_UK_BACKSLASH 0x64u

/* The ISO-UK and ANSI main blocks. The two differ in the Enter key, the key
 * beside the left Shift and the # key; the navigation cluster is shared. No
 * keypad: the key map sends nothing from it. */
static const bbc_pckbd_key_t iso[] = {
    {0x29, 0, 0, 4, "Esc"},
    {0x3A, 6, 0, 4, "F1"},
    {0x3B, 10, 0, 4, "F2"},
    {0x3C, 14, 0, 4, "F3"},
    {0x3D, 18, 0, 4, "F4"},
    {0x3E, 24, 0, 4, "F5"},
    {0x3F, 28, 0, 4, "F6"},
    {0x40, 32, 0, 4, "F7"},
    {0x41, 36, 0, 4, "F8"},
    {0x42, 42, 0, 4, "F9"},
    {0x43, 46, 0, 4, "F10"},
    {0x44, 50, 0, 4, "F11"},
    {0x45, 54, 0, 4, "F12"},
    {0x46, 62, 0, 4, "PrtS"},
    {0x47, 66, 0, 4, "ScrL"},
    {0x48, 70, 0, 4, "Paus"},
    {0x35, 0, 1, 4, "`"},
    {0x1E, 4, 1, 4, "1"},
    {0x1F, 8, 1, 4, "2"},
    {0x20, 12, 1, 4, "3"},
    {0x21, 16, 1, 4, "4"},
    {0x22, 20, 1, 4, "5"},
    {0x23, 24, 1, 4, "6"},
    {0x24, 28, 1, 4, "7"},
    {0x25, 32, 1, 4, "8"},
    {0x26, 36, 1, 4, "9"},
    {0x27, 40, 1, 4, "0"},
    {0x2D, 44, 1, 4, "-"},
    {0x2E, 48, 1, 4, "="},
    {0x2A, 52, 1, 8, "Bksp"},
    {0x49, 62, 1, 4, "Ins"},
    {0x4A, 66, 1, 4, "Home"},
    {0x4B, 70, 1, 4, "PgUp"},
    {0x2B, 0, 2, 6, "Tab"},
    {0x14, 6, 2, 4, "Q"},
    {0x1A, 10, 2, 4, "W"},
    {0x08, 14, 2, 4, "E"},
    {0x15, 18, 2, 4, "R"},
    {0x17, 22, 2, 4, "T"},
    {0x1C, 26, 2, 4, "Y"},
    {0x18, 30, 2, 4, "U"},
    {0x0C, 34, 2, 4, "I"},
    {0x12, 38, 2, 4, "O"},
    {0x13, 42, 2, 4, "P"},
    {0x2F, 46, 2, 4, "["},
    {0x30, 50, 2, 4, "]"},
    {0x28, 54, 2, 6, "Enter"},
    {0x4C, 62, 2, 4, "Del"},
    {0x4D, 66, 2, 4, "End"},
    {0x4E, 70, 2, 4, "PgDn"},
    {0x39, 0, 3, 7, "Caps"},
    {0x04, 7, 3, 4, "A"},
    {0x16, 11, 3, 4, "S"},
    {0x07, 15, 3, 4, "D"},
    {0x09, 19, 3, 4, "F"},
    {0x0A, 23, 3, 4, "G"},
    {0x0B, 27, 3, 4, "H"},
    {0x0D, 31, 3, 4, "J"},
    {0x0E, 35, 3, 4, "K"},
    {0x0F, 39, 3, 4, "L"},
    {0x33, 43, 3, 4, ";"},
    {0x34, 47, 3, 4, "'"},
    {0x32, 51, 3, 4, "#"},
    {0xE1, 0, 4, 5, "Shft"},
    {0x64, 5, 4, 4, "\\"},
    {0x1D, 9, 4, 4, "Z"},
    {0x1B, 13, 4, 4, "X"},
    {0x06, 17, 4, 4, "C"},
    {0x19, 21, 4, 4, "V"},
    {0x05, 25, 4, 4, "B"},
    {0x11, 29, 4, 4, "N"},
    {0x10, 33, 4, 4, "M"},
    {0x36, 37, 4, 4, ","},
    {0x37, 41, 4, 4, "."},
    {0x38, 45, 4, 4, "/"},
    {0xE5, 49, 4, 11, "Shift"},
    {0x52, 66, 4, 4, "Up"},
    {0xE0, 0, 5, 5, "Ctrl"},
    {0xE2, 10, 5, 5, "Alt"},
    {0x2C, 15, 5, 25, "Space"},
    {0xE6, 40, 5, 5, "AltG"},
    {0xE4, 50, 5, 5, "Ctrl"},
    {0x50, 62, 5, 4, "Left"},
    {0x51, 66, 5, 4, "Down"},
    {0x4F, 70, 5, 4, "Rght"},
};
static const bbc_pckbd_key_t ansi[] = {
    {0x29, 0, 0, 4, "Esc"},
    {0x3A, 6, 0, 4, "F1"},
    {0x3B, 10, 0, 4, "F2"},
    {0x3C, 14, 0, 4, "F3"},
    {0x3D, 18, 0, 4, "F4"},
    {0x3E, 24, 0, 4, "F5"},
    {0x3F, 28, 0, 4, "F6"},
    {0x40, 32, 0, 4, "F7"},
    {0x41, 36, 0, 4, "F8"},
    {0x42, 42, 0, 4, "F9"},
    {0x43, 46, 0, 4, "F10"},
    {0x44, 50, 0, 4, "F11"},
    {0x45, 54, 0, 4, "F12"},
    {0x46, 62, 0, 4, "PrtS"},
    {0x47, 66, 0, 4, "ScrL"},
    {0x48, 70, 0, 4, "Paus"},
    {0x35, 0, 1, 4, "`"},
    {0x1E, 4, 1, 4, "1"},
    {0x1F, 8, 1, 4, "2"},
    {0x20, 12, 1, 4, "3"},
    {0x21, 16, 1, 4, "4"},
    {0x22, 20, 1, 4, "5"},
    {0x23, 24, 1, 4, "6"},
    {0x24, 28, 1, 4, "7"},
    {0x25, 32, 1, 4, "8"},
    {0x26, 36, 1, 4, "9"},
    {0x27, 40, 1, 4, "0"},
    {0x2D, 44, 1, 4, "-"},
    {0x2E, 48, 1, 4, "="},
    {0x2A, 52, 1, 8, "Bksp"},
    {0x49, 62, 1, 4, "Ins"},
    {0x4A, 66, 1, 4, "Home"},
    {0x4B, 70, 1, 4, "PgUp"},
    {0x2B, 0, 2, 6, "Tab"},
    {0x14, 6, 2, 4, "Q"},
    {0x1A, 10, 2, 4, "W"},
    {0x08, 14, 2, 4, "E"},
    {0x15, 18, 2, 4, "R"},
    {0x17, 22, 2, 4, "T"},
    {0x1C, 26, 2, 4, "Y"},
    {0x18, 30, 2, 4, "U"},
    {0x0C, 34, 2, 4, "I"},
    {0x12, 38, 2, 4, "O"},
    {0x13, 42, 2, 4, "P"},
    {0x2F, 46, 2, 4, "["},
    {0x30, 50, 2, 4, "]"},
    {0x31, 54, 2, 6, "\\"},
    {0x4C, 62, 2, 4, "Del"},
    {0x4D, 66, 2, 4, "End"},
    {0x4E, 70, 2, 4, "PgDn"},
    {0x39, 0, 3, 7, "Caps"},
    {0x04, 7, 3, 4, "A"},
    {0x16, 11, 3, 4, "S"},
    {0x07, 15, 3, 4, "D"},
    {0x09, 19, 3, 4, "F"},
    {0x0A, 23, 3, 4, "G"},
    {0x0B, 27, 3, 4, "H"},
    {0x0D, 31, 3, 4, "J"},
    {0x0E, 35, 3, 4, "K"},
    {0x0F, 39, 3, 4, "L"},
    {0x33, 43, 3, 4, ";"},
    {0x34, 47, 3, 4, "'"},
    {0x28, 51, 3, 9, "Enter"},
    {0xE1, 0, 4, 9, "Shift"},
    {0x1D, 9, 4, 4, "Z"},
    {0x1B, 13, 4, 4, "X"},
    {0x06, 17, 4, 4, "C"},
    {0x19, 21, 4, 4, "V"},
    {0x05, 25, 4, 4, "B"},
    {0x11, 29, 4, 4, "N"},
    {0x10, 33, 4, 4, "M"},
    {0x36, 37, 4, 4, ","},
    {0x37, 41, 4, 4, "."},
    {0x38, 45, 4, 4, "/"},
    {0xE5, 49, 4, 11, "Shift"},
    {0x52, 66, 4, 4, "Up"},
    {0xE0, 0, 5, 5, "Ctrl"},
    {0xE2, 10, 5, 5, "Alt"},
    {0x2C, 15, 5, 25, "Space"},
    {0xE6, 40, 5, 5, "AltG"},
    {0xE4, 50, 5, 5, "Ctrl"},
    {0x50, 62, 5, 4, "Left"},
    {0x51, 66, 5, 4, "Down"},
    {0x4F, 70, 5, 4, "Rght"},
};

const bbc_pckbd_key_t *bbc_pckbd_keys(bbc_pckbd_variant_t variant,
                                      unsigned *count)
{
    if (variant == BBC_PCKBD_ANSI)
    {
        *count = (unsigned)(sizeof(ansi) / sizeof(ansi[0]));
        return ansi;
    }
    *count = (unsigned)(sizeof(iso) / sizeof(iso[0]));
    return iso;
}

static int ikn_of(unsigned usage)
{
    switch (usage)
    {
    case BBC_PCKBD_LSHIFT:
    case BBC_PCKBD_RSHIFT:
        return IKN_SHIFT;
    case BBC_PCKBD_LCTRL:
    case BBC_PCKBD_RCTRL:
        return IKN_CTRL;
    default:
        return bbc_keymap_usb((uint8_t)usage);
    }
}

const char *bbc_pckbd_function(unsigned usage, int (*has)(int ikn))
{
    unsigned count;
    const bbc_kbdlay_key_t *keys = bbc_kbdlay_keys(&count);
    int ikn = ikn_of(usage);

    if (ikn == BBC_KEY_NONE || (has != NULL && !has(ikn)))
    {
        return NULL;
    }
    for (unsigned i = 0; i < count; i++)
    {
        if (keys[i].ikn == ikn)
        {
            return keys[i].legend;
        }
    }
    return NULL;
}

bbc_pckbd_variant_t bbc_pckbd_variant(uint8_t *seen, const uint8_t keys[6])
{
    for (unsigned i = 0; i < 6u; i++)
    {
        if (keys[i] == USAGE_US_BACKSLASH)
        {
            *seen |= 1u;
        }
        else if (keys[i] == USAGE_HASH || keys[i] == USAGE_UK_BACKSLASH)
        {
            *seen |= 2u;
        }
    }
    return *seen == 1u ? BBC_PCKBD_ANSI : BBC_PCKBD_ISO;
}

static const bbc_hotkey_t *hotkey_of(unsigned usage)
{
    for (unsigned i = 0; i < BBC_HOTKEY_COUNT; i++)
    {
        if (!bbc_hotkeys[i].alt && bbc_hotkeys[i].usage == usage)
        {
            return &bbc_hotkeys[i];
        }
    }
    return NULL;
}

/* A legend that does not fit its key is shortened. */
static const char *short_legend(const char *legend, unsigned room)
{
    static const char *const pairs[][2] = {
        {"BREAK", "BRK"}, {"COPY", "CPY"}, {"CAPS", "CAP"},
        {"SLCK", "SLK"},  {"SHFT", "SH"},  {"CTRL", "CT"},
        {"RET", "RT"},    {"DEL", "DL"},   {"TAB", "TB"},
        {"Keyboard", "Kbd"}, {"Menu", "Mnu"},
    };

    if (strlen(legend) <= room)
    {
        return legend;
    }
    for (unsigned i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++)
    {
        if (strcmp(legend, pairs[i][0]) == 0 && strlen(pairs[i][1]) <= room)
        {
            return pairs[i][1];
        }
    }
    return legend;
}

static void put(char *line, uint8_t *attr, unsigned x, unsigned room,
                const char *s, uint8_t value)
{
    for (unsigned i = 0; i < room && s[i] != 0 && x + i < BBC_PCKBD_COLS;
         i++)
    {
        line[x + i] = s[i];
        attr[x + i] = value;
    }
}

void bbc_pckbd_render(char text[BBC_PCKBD_ROWS][BBC_PCKBD_COLS + 1],
                      uint8_t cell[BBC_PCKBD_ROWS][BBC_PCKBD_COLS],
                      bbc_pckbd_variant_t variant, int (*has)(int ikn),
                      const char *title)
{
    unsigned count;
    const bbc_pckbd_key_t *keys = bbc_pckbd_keys(variant, &count);

    for (unsigned r = 0; r < BBC_PCKBD_ROWS; r++)
    {
        memset(text[r], ' ', BBC_PCKBD_COLS);
        text[r][BBC_PCKBD_COLS] = 0;
        memset(cell[r], BBC_MENU_CELL_TEXT, BBC_PCKBD_COLS);
    }
    memset(cell[0], BBC_MENU_CELL_TITLE, BBC_PCKBD_COLS);
    put(text[0], cell[0], 2, BBC_PCKBD_COLS - 2u, title,
        BBC_MENU_CELL_TITLE);
    for (unsigned i = 0; i < count; i++)
    {
        const bbc_pckbd_key_t *k = &keys[i];
        unsigned row = 3u + 3u * k->row;
        const bbc_hotkey_t *hot = hotkey_of(k->usage);
        const char *what = hot != NULL ? hot->what
                                       : bbc_pckbd_function(k->usage, has);
        unsigned room = k->w - 1u;

        put(text[row], cell[row], k->x, room, k->cap, BBC_MENU_CELL_TEXT);
        if (what != NULL)
        {
            put(text[row + 1u], cell[row + 1u], k->x, room,
                short_legend(what, room),
                hot != NULL ? BBC_MENU_CELL_SELECTED_ON : BBC_MENU_CELL_ON);
        }
        else
        {
            put(text[row + 1u], cell[row + 1u], k->x, room, "-",
                BBC_MENU_CELL_DIM);
        }
    }
    put(text[24], cell[24], 2, BBC_PCKBD_COLS - 2u,
        "Top: the key on your keyboard. Below: what it does on the machine.",
        BBC_MENU_CELL_TEXT);
    put(text[25], cell[25], 2, BBC_PCKBD_COLS - 2u,
        "F11 or Alt+M: menu. Scroll Lock or Alt+K: this keyboard.",
        BBC_MENU_CELL_TEXT);
    put(text[27], cell[27], 2, BBC_PCKBD_COLS - 2u, "Press any key to close.",
        BBC_MENU_CELL_TEXT);
}
