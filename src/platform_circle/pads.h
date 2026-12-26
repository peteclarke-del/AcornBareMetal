#ifndef BBC_CIRCLE_PADS_H
#define BBC_CIRCLE_PADS_H

/* USB gamepads. Circle's drivers report each pad's state from the USB
 * interrupt; this keeps the latest state of up to PADS_MAX pads, normalised
 * to a bbc_pad_t, for the loop to read. */

#include <circle/devicenameservice.h>

extern "C" {
#include "bbc_joy.h"
}

#define PADS_MAX 4u

/* Notice new pads and forget unplugged ones. Called every field; it looks up
 * the PADS_MAX names once in 25 fields. */
void pads_attach(CDeviceNameService *devices);

/* How many pads are plugged in. */
unsigned pads_count(void);

/* The nth plugged pad (0 is the lowest-numbered): its latest state, or 0
 * when there is none. */
int pads_poll(unsigned nth, bbc_pad_t *out);

#endif
