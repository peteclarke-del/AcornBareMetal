#ifndef BBC_PINS_H
#define BBC_PINS_H

/* The 40-pin header's GPIO lines and who may use them.
 *
 * One table covers every claim the project makes: the Pi's own boot lines,
 * the serial log, the planned buses and the pins the user assigns to a fan
 * or a case. */

#ifdef __cplusplus
extern "C" {
#endif

/* The control line of the Pi 5 fan header, the only pin used there. */
#define BBC_PINS_PI5_FAN 45
/* The highest header GPIO on the Pi 3 and Pi 4. */
#define BBC_PINS_HEADER_MAX 27

/* Zero if the pin is free for a user-assigned output or input on this
 * board, else a reason in plain words. */
const char *bbc_pins_refusal(int pin, int pi5);

/* The same, for a case pin: the I2C pins 2 and 3 are allowed, as the
 * RetroFlag boards wire their buttons there. The header pins are not driven
 * on a Pi 5. */
const char *bbc_pins_case_refusal(int pin, int pi5);

/* Who holds each header pin. A claim names its user so that a clash can say
 * both. */
typedef struct
{
    const char *owner[BBC_PINS_HEADER_MAX + 1];
} bbc_pins_plan_t;

void bbc_pins_plan_init(bbc_pins_plan_t *plan);

/* Record a claim. Returns NULL when the pin was free, else the name of the
 * user that already holds it (the claim is not recorded). Pins outside the
 * header are not tracked. */
const char *bbc_pins_claim(bbc_pins_plan_t *plan, int pin, const char *user);

/* The last GPIO a DPI video mode takes (it takes 0 up to that one), or -1
 * for no DPI. `format` is the Circle DPI format, 2 to 7. */
int bbc_pins_dpi_last(int format);

/* Claim the pins of a DPI video mode for the user "DPI video". */
void bbc_pins_claim_dpi(bbc_pins_plan_t *plan, int format);

#ifdef __cplusplus
}
#endif

#endif
