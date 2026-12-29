#ifndef BBC_CIRCLE_MOUSE_H
#define BBC_CIRCLE_MOUSE_H

/* The USB mouse. Circle reports each movement and button change from the USB
 * interrupt; this adds them up for the loop to take once a field. */

#include <circle/devicenameservice.h>

/* Notice a newly plugged mouse and forget an unplugged one. Called every
 * field; it looks the device up once in 25 fields. */
void mouse_attach(CDeviceNameService *devices);

/* The counts since the last call, and the buttons held as an AMX mask: bit 0
 * left, 1 middle, 2 right. 0 when no mouse is plugged in. */
unsigned mouse_take(int *dx, int *dy);

#endif
