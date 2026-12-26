#ifndef BBC_HOTKEY_H
#define BBC_HOTKEY_H
/* The keys the emulator keeps for itself. The platform layer reads them to
 * act on them and the keyboard overlay reads them to draw them. */
#include <stdint.h>

#define BBC_HOTKEY_MENU_USAGE 0x44u     /* F11 */
#define BBC_HOTKEY_KEYBOARD_USAGE 0x47u /* Scroll Lock */
#define BBC_HOTKEY_USAGE_M 0x10u        /* Alt+M also opens the menu */
#define BBC_HOTKEY_USAGE_K 0x0Eu        /* Alt+K also shows the keyboard */

typedef struct
{
    uint8_t usage;
    uint8_t alt;       /* needs Alt held */
    const char *label; /* what the key cap is marked with */
    const char *what;  /* the emulator function, up to 8 characters */
} bbc_hotkey_t;

static const bbc_hotkey_t bbc_hotkeys[] = {
    {BBC_HOTKEY_MENU_USAGE, 0u, "F11", "Menu"},
    {BBC_HOTKEY_USAGE_M, 1u, "M", "Menu"},
    {BBC_HOTKEY_KEYBOARD_USAGE, 0u, "ScrLk", "Keyboard"},
    {BBC_HOTKEY_USAGE_K, 1u, "K", "Keyboard"},
};

#define BBC_HOTKEY_COUNT (sizeof(bbc_hotkeys) / sizeof(bbc_hotkeys[0]))

#endif
