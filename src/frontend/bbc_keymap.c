#include "bbc_keymap.h"

#include <stddef.h>

#define KEY_SHIFT 0x00
#define KEY_CTRL 0x01

/* HID usages 0x04 to 0x52, by position on a UK keyboard. */
static const int16_t usb_keys[0x53] = {
    [0x04] = 0x41, [0x05] = 0x64, [0x06] = 0x52, [0x07] = 0x32, /* a b c d */
    [0x08] = 0x22, [0x09] = 0x43, [0x0A] = 0x53, [0x0B] = 0x54, /* e f g h */
    [0x0C] = 0x25, [0x0D] = 0x45, [0x0E] = 0x46, [0x0F] = 0x56, /* i j k l */
    [0x10] = 0x65, [0x11] = 0x55, [0x12] = 0x36, [0x13] = 0x37, /* m n o p */
    [0x14] = 0x10, [0x15] = 0x33, [0x16] = 0x51, [0x17] = 0x23, /* q r s t */
    [0x18] = 0x35, [0x19] = 0x63, [0x1A] = 0x21, [0x1B] = 0x42, /* u v w x */
    [0x1C] = 0x44, [0x1D] = 0x61,                               /* y z */
    [0x1E] = 0x30, [0x1F] = 0x31, [0x20] = 0x11, [0x21] = 0x12, /* 1 2 3 4 */
    [0x22] = 0x13, [0x23] = 0x34, [0x24] = 0x24, [0x25] = 0x15, /* 5 6 7 8 */
    [0x26] = 0x26, [0x27] = 0x27,                               /* 9 0 */
    [0x28] = 0x49, /* Enter: RETURN */
    [0x29] = 0x70, /* Esc: ESCAPE */
    [0x2A] = 0x59, /* Backspace: DELETE */
    [0x2B] = 0x60, /* Tab: TAB */
    [0x2C] = 0x62, /* Space */
    [0x2D] = 0x17, /* - = */
    [0x2E] = 0x18, /* = + : ^ ~ */
    [0x2F] = 0x47, /* [ { : @ */
    [0x30] = 0x38, /* ] } : [ { */
    [0x31] = 0x78, /* US \ | : \ | */
    [0x32] = 0x58, /* # ~ : ] } */
    [0x33] = 0x57, /* ; + */
    [0x34] = 0x48, /* ' @ : : * */
    [0x35] = 0x28, /* ` : _ pound */
    [0x36] = 0x66, [0x37] = 0x67, [0x38] = 0x68, /* , . / */
    [0x39] = 0x40, /* Caps Lock: CAPS LOCK */
    [0x3A] = 0x71, [0x3B] = 0x72, [0x3C] = 0x73, [0x3D] = 0x14, /* F1-F4 */
    [0x3E] = 0x74, [0x3F] = 0x75, [0x40] = 0x16, [0x41] = 0x76, /* F5-F8 */
    [0x42] = 0x77, /* F9 */
    [0x43] = 0x20, /* F10: f0 */
    [0x45] = BBC_KEY_BREAK, /* F12 */
    [0x4C] = 0x59, /* Delete: DELETE */
    [0x4D] = 0x69, /* End: COPY */
    [0x4F] = 0x79, [0x50] = 0x19, [0x51] = 0x29, [0x52] = 0x39, /* arrows */
};

int bbc_keymap_usb(uint8_t usage)
{
    if (usage == 0x64u) {
        return 0x78; /* UK \ | beside the left shift */
    }
    if (usage < 0x04u || usage >= sizeof(usb_keys) / sizeof(usb_keys[0]) ||
        usb_keys[usage] == 0) {
        return BBC_KEY_NONE;
    }
    return usb_keys[usage];
}

static int has_key(const uint8_t keys[6], uint8_t usage)
{
    for (size_t i = 0; i < 6u; i++) {
        if (keys[i] == usage) {
            return 1;
        }
    }
    return 0;
}

static void send_modifiers(uint8_t before, uint8_t after, int down,
                           bbc_key_sink_t sink, void *context)
{
    /* Either Ctrl and either Shift. */
    int ctrl_before = (before & 0x11u) != 0u;
    int ctrl_after = (after & 0x11u) != 0u;
    int shift_before = (before & 0x22u) != 0u;
    int shift_after = (after & 0x22u) != 0u;

    if (ctrl_before != ctrl_after && ctrl_after == down) {
        sink(context, KEY_CTRL, down);
    }
    if (shift_before != shift_after && shift_after == down) {
        sink(context, KEY_SHIFT, down);
    }
}

void bbc_keymap_usb_report(bbc_usb_keys_t *state, uint8_t modifiers,
                           const uint8_t keys[6], bbc_key_sink_t sink,
                           void *context)
{
    for (size_t i = 0; i < 6u; i++) {
        if (keys[i] == 0x01u) {
            return;
        }
    }
    for (size_t i = 0; i < 6u; i++) {
        uint8_t usage = state->keys[i];
        int key = bbc_keymap_usb(usage);

        if (usage != 0u && key != BBC_KEY_NONE && !has_key(keys, usage)) {
            sink(context, key, 0);
        }
    }
    send_modifiers(state->modifiers, modifiers, 0, sink, context);
    send_modifiers(state->modifiers, modifiers, 1, sink, context);
    for (size_t i = 0; i < 6u; i++) {
        uint8_t usage = keys[i];
        int key = bbc_keymap_usb(usage);

        if (usage != 0u && key != BBC_KEY_NONE &&
            !has_key(state->keys, usage)) {
            sink(context, key, 1);
        }
    }
    state->modifiers = modifiers;
    for (size_t i = 0; i < 6u; i++) {
        state->keys[i] = keys[i];
    }
}

void bbc_keymap_usb_held(const bbc_usb_keys_t *state, bbc_key_sink_t sink,
                         void *context)
{
    send_modifiers(0, state->modifiers, 1, sink, context);
    for (size_t i = 0; i < 6u; i++) {
        int key = bbc_keymap_usb(state->keys[i]);

        if (state->keys[i] != 0u && key != BBC_KEY_NONE &&
            key != BBC_KEY_BREAK) {
            sink(context, key, 1);
        }
    }
}
