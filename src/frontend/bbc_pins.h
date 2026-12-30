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

#ifdef __cplusplus
}
#endif

#endif
