#ifndef DISC_FSD_H
#define DISC_FSD_H

/* FSD images (.fsd): a header, a title, and for each track its sectors as
 * recorded (logical track, head, sector and size, the data actually read and
 * an error byte), so that protected discs keep their deleted marks, bad CRCs,
 * short sectors and unreadable tracks. Single sided, FM, read only: a track
 * is built from the list when the head arrives.
 *
 * The file buffer belongs to the caller. */

#include <stddef.h>
#include <stdint.h>

#include "disc_image.h"

#define DISC_FSD 3

/* Set img up over an FSD file. Returns 0, or -1 if the file is not one this
 * reads (signature, track numbering, sizes, error bytes). */
int disc_fsd_open(disc_image_t *img, uint8_t *data, size_t size);

#endif
