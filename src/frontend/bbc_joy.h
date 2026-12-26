#ifndef BBC_JOY_H
#define BBC_JOY_H

/* Joysticks from the host: a gamepad's stick or d-pad, or keys. The platform
 * normalises each pad into a bbc_pad_t; everything here is portable. */

#include <stdint.h>

#include "joy.h"

/* Normalised pad buttons: bit numbers in bbc_pad_t.buttons. */
enum
{
    BBC_PAD_A,
    BBC_PAD_B,
    BBC_PAD_X,
    BBC_PAD_Y,
    BBC_PAD_LB,
    BBC_PAD_RB,
    BBC_PAD_LT,
    BBC_PAD_RT,
    BBC_PAD_BACK,
    BBC_PAD_START,
    BBC_PAD_L3,
    BBC_PAD_R3,
    BBC_PAD_BUTTONS
};

#define BBC_PAD_HAT_UP 0x01u
#define BBC_PAD_HAT_DOWN 0x02u
#define BBC_PAD_HAT_LEFT 0x04u
#define BBC_PAD_HAT_RIGHT 0x08u

/* One pad as last reported. Axes run -32768..32767 with 0 at the centre, right
 * and down positive; hat is the d-pad as BBC_PAD_HAT_ bits. */
typedef struct
{
    int16_t lx, ly, rx, ry;
    uint32_t buttons;
    uint8_t hat;
    uint8_t present;
} bbc_pad_t;

typedef enum
{
    BBC_JOY_SRC_STICK,
    BBC_JOY_SRC_DPAD,
    BBC_JOY_SRC_BOTH
} bbc_joy_source_t;

typedef struct
{
    unsigned deadzone;      /* percent of full travel, 0 to 50 */
    bbc_joy_source_t source;
    int fire1;              /* BBC_PAD_ button numbers */
    int fire2;
    int invert_x[2];        /* per port */
    int invert_y[2];
} bbc_joy_config_t;

void bbc_joy_config_defaults(bbc_joy_config_t *c);

/* The buttons and d-pad of a pad whose driver does not normalise them (a
 * generic HID pad). raw holds HID buttons 1 to 12 in bits 0 to 11, laid out as
 * the common A, B, X, Y, LB, RB, Back, Start, L3, R3; each hat reads 0 to 7
 * clockwise from up, anything else is centred. Sets pad->buttons and hat. */
void bbc_pad_from_hid(bbc_pad_t *pad, uint32_t raw, const int *hats, int nhats);

/* Button name as written in acorn.ini ("a", "lb", "start"...), or -1. */
int bbc_joy_button_find(const char *name);
const char *bbc_joy_button_name(int button);

/* The stick a pad gives a port: the left stick past the dead zone, rescaled so
 * that full travel is still full, and/or the d-pad at full travel. */
void bbc_joy_stick_from_pad(const bbc_joy_config_t *c, int port,
                            const bbc_pad_t *pad, joy_stick_t *out);

/* A joystick on the keyboard. Keys are USB usages; the modifiers are 0xE0
 * to 0xE7 as in the HID keyboard page. */
typedef struct
{
    uint8_t up, down, left, right, fire, fire2;
} bbc_joy_keys_t;

void bbc_joy_keys_defaults(bbc_joy_keys_t *k);

/* A USB usage as written in acorn.ini: a to z, 0 to 9, f1 to f12, the cursor
 * keys, enter, esc, space and the modifiers (lctrl, rshift...). The name goes
 * in buf, which holds BBC_JOY_NAME_MAX bytes; NULL for a key without one. */
#define BBC_JOY_NAME_MAX 8
const char *bbc_joy_usage_name(unsigned usage, char *buf);
/* The usage a name stands for, or 0. */
unsigned bbc_joy_usage_find(const char *name);

/* The next key after usage in a cycle of the named keys, and 0 (no key)
 * between the end and the start. */
unsigned bbc_joy_usage_next(unsigned usage);

/* The stick the keys held in a boot-protocol report make. */
void bbc_joy_keys_stick(const bbc_joy_keys_t *k, const uint8_t keys[6],
                        uint8_t modifiers, joy_stick_t *out);

/* Take the joystick's keys out of a report so they do not also reach the
 * keyboard matrix. */
void bbc_joy_keys_strip(const bbc_joy_keys_t *k, uint8_t keys[6],
                        uint8_t *modifiers);

/* Pad buttons that press keyboard keys: the key a button is, by USB usage. A
 * button has one key. */
#define BBC_JOY_PADKEYS 16

typedef struct
{
    int8_t button;      /* BBC_PAD_ */
    uint8_t usage;
} bbc_joy_padkey_t;

typedef struct
{
    bbc_joy_padkey_t key[BBC_JOY_PADKEYS];
    int count;
} bbc_joy_padkeys_t;

/* Make a button press a key, replacing its old key; usage 0 takes the button
 * out. Returns -1 when the list is full. */
int bbc_joy_padkeys_set(bbc_joy_padkeys_t *p, int button, unsigned usage);

/* The keys the pressed buttons make, without repeats; returns how many. */
int bbc_joy_padkeys_usages(const bbc_joy_padkeys_t *p, uint32_t buttons,
                           uint8_t out[BBC_JOY_PADKEYS]);

/* Steering the menu with a pad: the d-pad or the left stick past half
 * travel, A to enter and B to go back. A held direction repeats after
 * BBC_JOY_NAV_DELAY_US and then every BBC_JOY_NAV_REPEAT_US. */
#define BBC_JOY_NAV_DELAY_US 400000u
#define BBC_JOY_NAV_REPEAT_US 100000u

typedef enum
{
    BBC_JOY_NAV_NONE,
    BBC_JOY_NAV_UP,
    BBC_JOY_NAV_DOWN,
    BBC_JOY_NAV_LEFT,
    BBC_JOY_NAV_RIGHT,
    BBC_JOY_NAV_ENTER,
    BBC_JOY_NAV_BACK
} bbc_joy_nav_key_t;

/* What one pad last did, kept between calls; start it zeroed. */
typedef struct
{
    uint32_t buttons;
    bbc_joy_nav_key_t dir;
    uint64_t repeat_at;
} bbc_joy_nav_t;

/* The menu key a pad's new state gives at time now_us, once per press, or
 * BBC_JOY_NAV_NONE. *start is set when Start went down. Call it with every
 * report whether or not the menu is open, so a press is never seen late. */
bbc_joy_nav_key_t bbc_joy_nav(bbc_joy_nav_t *st, const bbc_pad_t *pad,
                              uint64_t now_us, int *start);

#endif
