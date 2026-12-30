#ifndef BBC_CASE_H
#define BBC_CASE_H

/* A case with buttons, an LED and a power latch wired to GPIO.
 *
 * The settings name the preset and the pins it fills in; individual keys in
 * acorn.ini override a preset. The decision logic has no Circle types and no
 * clock of its own. */

#include "bbc_fan.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BBC_CASE_NO_PIN (-1)

typedef enum
{
    BBC_CASE_NONE,
    BBC_CASE_RETROFLAG,     /* NESPi+, NESPi 4, SUPERPi, MEGAPi */
    BBC_CASE_RETROFLAG_GPI, /* GPi Case */
    BBC_CASE_GEEKWORM_XC1,  /* X-C1 board, NASPi */
    BBC_CASE_ARGON_ONE,     /* button only; its I2C fan is not driven */
    BBC_CASE_PI5,           /* official Pi 5 fan header */
    BBC_CASE_FAN,           /* a plain header fan: set fan_pin */
    BBC_CASE_CUSTOM,        /* every pin from acorn.ini */
    BBC_CASE_PRESETS
} bbc_case_preset_t;

typedef enum
{
    BBC_CASE_POWER_AUTO,      /* the preset decides, momentary for custom */
    BBC_CASE_POWER_MOMENTARY, /* a button: held long enough shuts down */
    BBC_CASE_POWER_LATCHING   /* a slide switch: a change shuts down */
} bbc_case_power_mode_t;

typedef enum
{
    BBC_CASE_SHORT_NONE,
    BBC_CASE_SHORT_BREAK /* short press of reset is BREAK */
} bbc_case_short_t;

typedef enum
{
    BBC_CASE_LONG_NONE,
    BBC_CASE_LONG_RESET /* held reset is a power-on reset */
} bbc_case_long_t;

typedef struct
{
    int pin; /* BBC_CASE_NO_PIN when unused */
    int active_high;
} bbc_case_pin_t;

typedef struct
{
    bbc_case_preset_t preset;
    bbc_case_pin_t power; /* input */
    bbc_case_pin_t reset; /* input */
    bbc_case_pin_t hold;  /* output, driven active at start */
    bbc_case_pin_t hold2; /* second output; only the X-C1 preset uses it */
    bbc_case_pin_t led;   /* output */
    bbc_case_power_mode_t power_mode;
    bbc_case_short_t reset_short;
    bbc_case_long_t reset_long;
} bbc_case_settings_t;

/* The settings of `none`: no pins, nothing read or driven. */
void bbc_case_defaults(bbc_case_settings_t *s);

/* The name used in acorn.ini and the menu, for a preset. */
const char *bbc_case_preset_name(bbc_case_preset_t p);

/* A preset from its name or one of its aliases (megapi, nespi4, naspi, and
 * so on). Returns 0 and leaves *p alone when the name is unknown. */
int bbc_case_preset_from_name(const char *name, bbc_case_preset_t *p);

/* Overwrite every pin and mode of *s with the preset's. For `custom` and
 * `none` all pins are unset. */
void bbc_case_preset_fill(bbc_case_preset_t p, bbc_case_settings_t *s);

/* The fan pin a preset implies, or BBC_FAN_NO_PIN. */
int bbc_case_preset_fan_pin(bbc_case_preset_t p);

/* power_mode with `auto` resolved: latching for RetroFlag, else momentary. */
bbc_case_power_mode_t bbc_case_power_mode(const bbc_case_settings_t *s);

#ifdef __cplusplus
}
#endif

#endif
