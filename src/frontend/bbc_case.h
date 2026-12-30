#ifndef BBC_CASE_H
#define BBC_CASE_H

/* A case with buttons, an LED and a power latch wired to GPIO.
 *
 * The settings name the preset and the pins it fills in; individual keys in
 * acorn.ini override a preset. The decision logic has no Circle types and no
 * clock of its own. */

#include "bbc_fan.h"
#include "bbc_pins.h"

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
    BBC_CASE_POWER_LATCHING,  /* a slide switch: a change shuts down */
    BBC_CASE_POWER_PULSE      /* a board that signals by pulse width: a short
                                 pulse is a reboot request, a long one a
                                 shutdown */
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
    bbc_case_pin_t hold2; /* output idle off: the board's software button */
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

/* Timings, in milliseconds. The platform debounces the raw levels first. */
#define BBC_CASE_SETTLE_MS 50u        /* a latching switch is read after this */
#define BBC_CASE_POWER_HOLD_MS 500u   /* a button held this long shuts down */
#define BBC_CASE_PULSE_REBOOT_MS 200u  /* a pulse mode press this long reboots */
#define BBC_CASE_PULSE_HALT_MS 600u    /* and this long shuts down */
#define BBC_CASE_CUT_PULSE_MS 4000u    /* a shutdown request on hold2 */
#define BBC_CASE_RESET_LONG_MS 1000u  /* reset held this long is a power-on reset */
#define BBC_CASE_LED_HALF_MS 125u     /* 4 Hz flash */

/* Raw input levels, one bit per input. */
#define BBC_CASE_IN_POWER 1u
#define BBC_CASE_IN_RESET 2u

typedef enum
{
    BBC_CASE_ACT_NONE,
    BBC_CASE_ACT_BREAK_DOWN,    /* press the BREAK key */
    BBC_CASE_ACT_BREAK_UP,      /* release it */
    BBC_CASE_ACT_POWER_ON_RESET, /* release BREAK and reset as at power-on */
    BBC_CASE_ACT_SHUTDOWN       /* flush, unmount, drop the power latch */
} bbc_case_action_t;

typedef struct
{
    int started;
    unsigned start_ms;
    int power_known; /* the latching rest level has been read */
    int power_rest;  /* the level that means run */
    int power_down;
    unsigned power_since;
    int reset_down;
    unsigned reset_since;
    int break_held;
    int reset_fired;
    int done; /* a shutdown has been signalled: nothing more happens */
} bbc_case_state_t;

void bbc_case_init(bbc_case_state_t *st);

/* One step with the debounced raw levels and the time. Returns the action
 * to take, at most one per call; call again on the next tick. A latching
 * switch is read once after BBC_CASE_SETTLE_MS, and that level means run: a
 * later change shuts down. A button shuts down when held for
 * BBC_CASE_POWER_HOLD_MS. A short reset press is BREAK, held for
 * BBC_CASE_RESET_LONG_MS it is a power-on reset; each can be set to none. */
bbc_case_action_t bbc_case_step(bbc_case_state_t *st,
                                const bbc_case_settings_t *s, unsigned now_ms,
                                unsigned levels);

/* Where the case is, for the power-hold outputs. */
typedef enum
{
    BBC_CASE_PHASE_RUN, /* the emulator is running */
    BBC_CASE_PHASE_CUT  /* unmounted: the case may cut power */
} bbc_case_phase_t;

/* Whether hold output `second` (0 hold, 1 hold2) is driven active in a
 * phase. hold is active while running and drops to cut power. hold2 is a
 * pulse line: idle while running, then active for BBC_CASE_CUT_PULSE_MS to
 * ask a board that was not told by its own button. Returns 0 for a pin that
 * is not set. */
int bbc_case_hold_active(const bbc_case_settings_t *s, int second,
                         bbc_case_phase_t phase);

/* The LED: on while running, flashing while the card is busy, off once a
 * shutdown has been signalled. */
int bbc_case_led(const bbc_case_state_t *st, unsigned now_ms, int card_busy);

/* The outputs and inputs the case and fan take, checked as a set. */
typedef enum
{
    BBC_CASE_USER_FAN,
    BBC_CASE_USER_POWER,
    BBC_CASE_USER_RESET,
    BBC_CASE_USER_HOLD,
    BBC_CASE_USER_HOLD2,
    BBC_CASE_USER_LED,
    BBC_CASE_USERS
} bbc_case_user_t;

#define BBC_CASE_WHY_MAX 96

typedef struct
{
    unsigned refused; /* bit n set when user n may not take its pin */
    char why[BBC_CASE_USERS][BBC_CASE_WHY_MAX];
} bbc_case_check_t;

/* Check every pin against the pin table and against each other, in the
 * order fan, power, reset, hold, hold2, LED: a clash leaves the later user
 * off and names both, as "GPIO 14: case LED and the fan". A refused hold pin
 * is never half-driven. dpi_format is 0 for no DPI video. Returns the number
 * of refused users. */
int bbc_case_check(const bbc_case_settings_t *s, const bbc_fan_settings_t *fan,
                   int pi5, int dpi_format, bbc_case_check_t *out);

/* Display name of a user: "fan", "case power button", ... */
const char *bbc_case_user_name(bbc_case_user_t u);

/* A case with no pins, for the host test server: a press is simulated by
 * running the decisions on a clock that only moves when told to. */
typedef struct
{
    bbc_case_state_t st;
    unsigned now_ms;
    unsigned pressed; /* BBC_CASE_IN_ bits held down */
} bbc_case_sim_t;

/* Start the simulation at rest and let a latching switch settle. */
void bbc_case_sim_init(bbc_case_sim_t *sim, const bbc_case_settings_t *s);

/* Press or release an input (BBC_CASE_IN_POWER or BBC_CASE_IN_RESET), then
 * let ms milliseconds pass (at least one step). Returns how many actions
 * were produced, up to cap, written to acts. */
int bbc_case_sim_input(bbc_case_sim_t *sim, const bbc_case_settings_t *s,
                       unsigned input, int down, unsigned ms,
                       bbc_case_action_t *acts, int cap);

#ifdef __cplusplus
}
#endif

#endif
