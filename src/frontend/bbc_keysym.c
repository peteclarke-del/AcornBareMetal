#include "bbc_keysym.h"

#include <stddef.h>

#define KEY_SHIFT 0x00
#define KEY_CTRL 0x01

/* Printable ASCII 0x20 to 0x7E: the BBC key, and SH set if SHIFT must be
 * down. Letters carry no SHIFT bit, so the user's is kept. */
#define SH 0x200

static const int16_t ascii_keys[0x5F] = {
    [' ' - 0x20] = 0x62,
    ['!' - 0x20] = 0x30 | SH,  ['"' - 0x20] = 0x31 | SH,
    ['#' - 0x20] = 0x11 | SH,  ['$' - 0x20] = 0x12 | SH,
    ['%' - 0x20] = 0x13 | SH,  ['&' - 0x20] = 0x34 | SH,
    ['\'' - 0x20] = 0x24 | SH, ['(' - 0x20] = 0x15 | SH,
    [')' - 0x20] = 0x26 | SH,  ['*' - 0x20] = 0x48 | SH,
    ['+' - 0x20] = 0x57 | SH,  [',' - 0x20] = 0x66,
    ['-' - 0x20] = 0x17,       ['.' - 0x20] = 0x67,
    ['/' - 0x20] = 0x68,
    ['0' - 0x20] = 0x27,       ['1' - 0x20] = 0x30,
    ['2' - 0x20] = 0x31,       ['3' - 0x20] = 0x11,
    ['4' - 0x20] = 0x12,       ['5' - 0x20] = 0x13,
    ['6' - 0x20] = 0x34,       ['7' - 0x20] = 0x24,
    ['8' - 0x20] = 0x15,       ['9' - 0x20] = 0x26,
    [':' - 0x20] = 0x48,       [';' - 0x20] = 0x57,
    ['<' - 0x20] = 0x66 | SH,  ['=' - 0x20] = 0x17 | SH,
    ['>' - 0x20] = 0x67 | SH,  ['?' - 0x20] = 0x68 | SH,
    ['@' - 0x20] = 0x47,
    ['[' - 0x20] = 0x38,       ['\\' - 0x20] = 0x78,
    [']' - 0x20] = 0x58,       ['^' - 0x20] = 0x18,
    ['_' - 0x20] = 0x28,       ['`' - 0x20] = 0x28 | SH,
    ['{' - 0x20] = 0x38 | SH,  ['|' - 0x20] = 0x78 | SH,
    ['}' - 0x20] = 0x58 | SH,  ['~' - 0x20] = 0x18 | SH,
};

/* The letters a to z. */
static const uint8_t letter_keys[26] = {
    0x41, 0x64, 0x52, 0x32, 0x22, 0x43, 0x53, 0x54, 0x25, 0x45, 0x46, 0x56,
    0x65, 0x55, 0x36, 0x37, 0x10, 0x33, 0x51, 0x23, 0x35, 0x63, 0x21, 0x42,
    0x44, 0x61,
};

/* F1 to F9, F10 (f0) and F12 (BREAK); F11 is no BBC key. */
static const int16_t function_keys[12] = {
    0x71, 0x72, 0x73, 0x14, 0x74, 0x75, 0x16, 0x76, 0x77, 0x20, BBC_KEY_NONE,
    BBC_KEY_BREAK,
};

static int ascii_key(uint32_t c, int *shift)
{
    if (c >= 'A' && c <= 'Z')
    {
        c += 'a' - 'A';
    }
    if (c >= 'a' && c <= 'z')
    {
        *shift = -1;
        return letter_keys[c - 'a'];
    }
    if (c < 0x20u || c > 0x7Eu || ascii_keys[c - 0x20u] == 0)
    {
        return BBC_KEY_NONE;
    }
    *shift = c == ' ' ? -1 : (ascii_keys[c - 0x20u] & SH) != 0;
    return ascii_keys[c - 0x20u] & 0xFF;
}

int bbc_keysym_bbc(uint32_t keysym, int *shift)
{
    *shift = -1;
    if (keysym >= 0x20u && keysym <= 0x7Eu)
    {
        return ascii_key(keysym, shift);
    }
    if (keysym == 0xA3u)
    {
        *shift = 1;
        return 0x28;
    }
    if (keysym >= 0xFFB0u && keysym <= 0xFFB9u)
    {
        return ascii_key('0' + (keysym - 0xFFB0u), shift);
    }
    if (keysym >= 0xFFBEu && keysym <= 0xFFC9u)
    {
        return function_keys[keysym - 0xFFBEu];
    }
    switch (keysym)
    {
    case 0xFF0Du:
    case 0xFF8Du:
        return 0x49; /* RETURN */
    case 0xFF08u:
    case 0xFFFFu:
        return 0x59; /* DELETE */
    case 0xFF1Bu:
        return 0x70; /* ESCAPE */
    case 0xFF09u:
        return 0x60; /* TAB */
    case 0xFF51u:
        return 0x19; /* left */
    case 0xFF52u:
        return 0x39; /* up */
    case 0xFF53u:
        return 0x79; /* right */
    case 0xFF54u:
        return 0x29; /* down */
    case 0xFF13u:
        return BBC_KEY_BREAK; /* Pause */
    case 0xFF57u:
        return 0x69; /* COPY */
    case 0xFFE1u:
    case 0xFFE2u:
        return KEY_SHIFT;
    case 0xFFE3u:
    case 0xFFE4u:
        return KEY_CTRL;
    case 0xFFE5u:
        return 0x40; /* CAPS LOCK */
    case 0xFFAAu:
        return ascii_key('*', shift);
    case 0xFFABu:
        return ascii_key('+', shift);
    case 0xFFADu:
        return ascii_key('-', shift);
    case 0xFFAEu:
        return ascii_key('.', shift);
    case 0xFFAFu:
        return ascii_key('/', shift);
    case 0xFFBDu:
        return ascii_key('=', shift);
    default:
        return BBC_KEY_NONE;
    }
}

uint8_t bbc_keysym_usb(uint32_t keysym)
{
    if (keysym >= 'A' && keysym <= 'Z')
    {
        keysym += 'a' - 'A';
    }
    if (keysym >= 'a' && keysym <= 'z')
    {
        return (uint8_t)(0x04u + (keysym - 'a'));
    }
    if (keysym >= 0xFFB0u && keysym <= 0xFFB9u)
    {
        keysym = '0' + (keysym - 0xFFB0u);
    }
    if (keysym >= '1' && keysym <= '9')
    {
        return (uint8_t)(0x1Eu + (keysym - '1'));
    }
    if (keysym >= 0xFFBEu && keysym <= 0xFFC9u)
    {
        return (uint8_t)(0x3Au + (keysym - 0xFFBEu));
    }
    switch (keysym)
    {
    case '0':
        return 0x27;
    case ' ':
        return 0x2C;
    case 0xFF0Du:
        return 0x28;
    case 0xFF8Du:
        return 0x58;
    case 0xFF1Bu:
        return 0x29;
    case 0xFF08u:
        return 0x2A;
    case 0xFF09u:
        return 0x2B;
    case 0xFFFFu:
        return 0x4C;
    case 0xFF50u:
        return 0x4A;
    case 0xFF55u:
        return 0x4B;
    case 0xFF57u:
        return 0x4D;
    case 0xFF56u:
        return 0x4E;
    case 0xFF53u:
        return 0x4F;
    case 0xFF51u:
        return 0x50;
    case 0xFF54u:
        return 0x51;
    case 0xFF52u:
        return 0x52;
    default:
        return 0;
    }
}

/* The SHIFT the BBC should see: what the latest held key forces, else the
 * user's own. */
static void sync_shift(bbc_keysym_state_t *s, bbc_key_sink_t sink,
                       void *context)
{
    int want = s->shift_keys != 0;

    for (int i = s->count - 1; i >= 0; i--)
    {
        if (s->held[i].shift >= 0)
        {
            want = s->held[i].shift;
            break;
        }
    }
    if (want != s->bbc_shift)
    {
        s->bbc_shift = (uint8_t)want;
        sink(context, KEY_SHIFT, want);
    }
}

static int find_held(const bbc_keysym_state_t *s, int key)
{
    for (int i = 0; i < s->count; i++)
    {
        if (s->held[i].key == key)
        {
            return i;
        }
    }
    return -1;
}

static void drop_held(bbc_keysym_state_t *s, int index)
{
    for (int i = index; i + 1 < s->count; i++)
    {
        s->held[i] = s->held[i + 1];
    }
    s->count--;
}

void bbc_keysym_event(bbc_keysym_state_t *state, uint32_t keysym, int down,
                      bbc_key_sink_t sink, void *context)
{
    int shift;
    int key = bbc_keysym_bbc(keysym, &shift);
    int at;

    if (key == BBC_KEY_NONE)
    {
        return;
    }
    if (key == KEY_SHIFT)
    {
        uint8_t bit = keysym == 0xFFE2u ? 2u : 1u;

        state->shift_keys = (uint8_t)(down ? state->shift_keys | bit
                                           : state->shift_keys & ~bit);
        sync_shift(state, sink, context);
        return;
    }
    at = find_held(state, key);
    if (!down)
    {
        if (at >= 0)
        {
            drop_held(state, at);
            sink(context, key, 0);
            sync_shift(state, sink, context);
        }
        return;
    }
    if (at >= 0 || state->count >= BBC_KEYSYM_HELD)
    {
        return;
    }
    state->held[state->count].key = (int16_t)key;
    state->held[state->count].shift = (int8_t)shift;
    state->count++;
    sync_shift(state, sink, context);
    sink(context, key, 1);
}

void bbc_keysym_release_all(bbc_keysym_state_t *state, bbc_key_sink_t sink,
                            void *context)
{
    while (state->count > 0)
    {
        state->count--;
        sink(context, state->held[state->count].key, 0);
    }
    state->shift_keys = 0;
    if (state->bbc_shift)
    {
        state->bbc_shift = 0;
        sink(context, KEY_SHIFT, 0);
    }
}
