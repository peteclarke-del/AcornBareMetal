#ifndef BBC_POINTER_H
#define BBC_POINTER_H

/* Turns a viewer's absolute pointer positions into mouse counts. The first
 * position after a connection only sets the origin, so a viewer that joins
 * mid-screen does not throw the mouse across it. Positions are clipped to the
 * picture, so a pointer dragged past the edge does not bank movement. The
 * counts not yet taken are capped, so a mouse that is never read does not
 * overflow them.
 *
 * The state is not locked: the event and take calls must run on the same
 * core, as the cooperative scheduler runs the remote task and the live loop. */

#define BBC_POINTER_SCALE 2 /* mouse counts per picture pixel */
#define BBC_POINTER_BANK 32767 /* most counts held on either axis */

typedef struct
{
    int width, height;
    int have; /* a position has been seen */
    int x, y;
    int dx, dy; /* counts not yet taken */
    unsigned buttons; /* bit 0 left, 1 middle, 2 right */
} bbc_pointer_t;

void bbc_pointer_init(bbc_pointer_t *p, int width, int height);
/* A viewer event: the RFB button mask and the position. */
void bbc_pointer_event(bbc_pointer_t *p, unsigned buttons, int x, int y);
/* The viewer has gone: forget the position and release the buttons. */
void bbc_pointer_reset(bbc_pointer_t *p);
/* Hands over and clears the counts; returns the button mask. */
unsigned bbc_pointer_take(bbc_pointer_t *p, int *dx, int *dy);

#endif
