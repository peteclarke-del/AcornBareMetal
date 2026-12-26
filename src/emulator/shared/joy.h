#ifndef JOY_H
#define JOY_H

#include <stdint.h>

/* One joystick as the machines see it. Axes run -32768..32767 with 0 at the
 * centre, X positive to the right and Y positive downwards. */
#define JOY_FIRE1 0x01u
#define JOY_FIRE2 0x02u

typedef struct
{
    int16_t x, y;
    uint8_t buttons;
} joy_stick_t;

#endif
