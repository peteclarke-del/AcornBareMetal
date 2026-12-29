#ifndef DISC_OPEN_H
#define DISC_OPEN_H

/* Open a track image file (HFE or FSD) by its signature. */

#include "disc_image.h"

#define DISC_OPEN_NOT_TRACKS 1

/* Returns 0 with img set up, DISC_OPEN_NOT_TRACKS if data is not a track
 * image (so it is a sector image), or -1 if it is an HFE file that cannot be
 * read. */
int disc_open_tracks(disc_image_t *img, uint8_t *data, size_t size);

#endif
