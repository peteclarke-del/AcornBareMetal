#ifndef DISC_IMAGE_H
#define DISC_IMAGE_H

/* A disc held in memory, read and written one track at a time. A sector image
 * (.ssd .dsd .adf .adl) is turned into a standard track when the head arrives
 * and written back to the sector buffer only when the track still has the
 * image's shape. */

#include "disc_track.h"

#define DISC_SECTOR 0
#define DISC_CUSTOM 1 /* tracks supplied by the load and store hooks */

/* Ticks of the 2 MHz clock a drive stays not ready after its disc is changed:
 * the time to take one disc out and put another in. */
#define DISC_CHANGE_TIME 2000000u

/* disc_image_store: the track cannot be kept in this image. */
#define DISC_SHAPE (-2)

typedef struct disc_image
{
    int format;
    uint8_t *data; /* caller owned, never NULL for a disc in a drive */
    size_t size;
    int enc;
    int sides;
    int tracks;
    int sectors; /* per track, sector images only */
    int sector_size;
    int writable;
    int dirty;

    /* Track formats: decode the track at cyl and side into t (0, or -1 if
     * there is none), and keep t as that track (0, DISC_SHAPE or -1). A
     * NULL store makes the disc read only. */
    int (*load)(const struct disc_image *img, int cyl, int side,
                disc_track_t *t);
    int (*store)(struct disc_image *img, int cyl, int side,
                 const disc_track_t *t);
    void *priv;

    /* A sector image that is asked to hold a track it cannot (DISC_SHAPE)
     * calls convert, which turns it into a track image over spare. */
    int (*convert)(struct disc_image *img);
    uint8_t *spare;
    size_t spare_cap;
    int converted;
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

/* The first 512 bytes of the disc (sectors 0 and 1 of track 0, side 0), as the
 * boot option checks read them. Returns 0, or -1 if the disc has no such
 * sectors. */
int disc_image_head(const disc_image_t *img, uint8_t out[512]);

/* The bytes of sector r on a sector image, or NULL if the image has no such
 * whole sector. Writes through it bypass the track model: the caller drops
 * any track it holds. */
uint8_t *disc_image_sector_ptr(disc_image_t *img, int cyl, int side, int r);

#endif
