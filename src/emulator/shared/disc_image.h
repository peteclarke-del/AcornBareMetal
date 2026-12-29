#ifndef DISC_IMAGE_H
#define DISC_IMAGE_H

/* A disc held in memory, read and written one track at a time. A sector image
 * (.ssd .dsd .adf .adl) is turned into a standard track when the head arrives
 * and written back to the sector buffer only when the track still has the
 * image's shape. */

#include "disc_track.h"

#define DISC_SECTOR 0

/* disc_image_store: the track cannot be kept in this image. */
#define DISC_SHAPE (-2)

typedef struct disc_image
{
    int format;
    uint8_t *data; /* caller owned */
    size_t size;
    int enc;
    int sides;
    int tracks;
    int sectors; /* per track, sector images only */
    int sector_size;
    int writable;
    int dirty;
} disc_image_t;

/* A sector image: sectors of sector_size bytes numbered from 0, tracks
 * interleaved by side (the order of .dsd and .adf files). */
void disc_image_sector_init(disc_image_t *img, uint8_t *data, size_t size,
                            int enc, int sides, int tracks, int sectors,
                            int sector_size);

/* Fill t with the track under the head. Returns 0, or -1 if the position is
 * outside the disc. */
int disc_image_load(const disc_image_t *img, int cyl, int side,
                    disc_track_t *t);

/* Keep t as the track at cyl and side. Returns 0, DISC_SHAPE if the image
 * cannot hold it, or -1 if the disc is read only or the position is outside
 * it. */
int disc_image_store(disc_image_t *img, int cyl, int side,
                     const disc_track_t *t);

/* The bytes of sector r on a sector image, or NULL if the image has no such
 * whole sector. Writes through it bypass the track model: the caller drops
 * any track it holds. */
uint8_t *disc_image_sector_ptr(disc_image_t *img, int cyl, int side, int r);

#endif
