#ifndef TRACK_BUILD_H
#define TRACK_BUILD_H

/* A disc of one hand-built track for the controller tests: the track is
 * served at one cylinder, any side, and every other cylinder is blank. A
 * track the controller stores back replaces it. */

#include <string.h>

#include "disc_image.h"

typedef struct
{
    disc_track_t track;
    int cyl;
    int stores;
    uint8_t dummy;
    disc_image_t img;
} mem_disc_t;

static int mem_load(const disc_image_t *img, int cyl, int side,
                    disc_track_t *t)
{
    const mem_disc_t *m = img->priv;

    (void)side;
    if (cyl == m->cyl)
    {
        *t = m->track;
    }
    else
    {
        disc_track_clear(t, m->track.enc);
    }
    return 0;
}

static int mem_store(disc_image_t *img, int cyl, int side,
                     const disc_track_t *t)
{
    mem_disc_t *m = img->priv;

    (void)side;
    if (cyl != m->cyl)
    {
        return -1;
    }
    m->track = *t;
    m->stores++;
    img->dirty = 1;
    return 0;
}

/* An empty track of the given encoding at cylinder cyl, to be filled with
 * disc_track_add_sector and sealed with mem_disc_ready. */
static void mem_disc_init(mem_disc_t *m, int enc, int cyl)
{
    memset(m, 0, sizeof(*m));
    disc_track_clear(&m->track, enc);
    m->cyl = cyl;
    m->img.format = DISC_CUSTOM;
    m->img.data = &m->dummy;
    m->img.size = 1;
    m->img.enc = enc;
    m->img.sides = 1;
    m->img.tracks = 80;
    m->img.writable = 1;
    m->img.load = mem_load;
    m->img.store = mem_store;
    m->img.priv = m;
}

static void mem_disc_ready(mem_disc_t *m)
{
    disc_track_scan(&m->track);
}

/* FM track 5 with a deleted sector, a bad data CRC, a bad header CRC and the
 * same ID twice, as protected discs carry. */
static void mem_disc_odd(mem_disc_t *m)
{
    static uint8_t a[256];
    static uint8_t b[256];

    memset(a, 0xA5, sizeof a);
    memset(b, 0x5A, sizeof b);
    mem_disc_init(m, DISC_FM, 5);
    m->track.cursor = 0;
    disc_track_add_sector(&m->track, 5, 0, 1, 1, DISC_DAM, a, 256, 0);
    m->track.cursor = 624;
    disc_track_add_sector(&m->track, 5, 0, 2, 1, DISC_DDAM, a, 256, 0);
    m->track.cursor = 936;
    disc_track_add_sector(&m->track, 5, 0, 3, 1, DISC_DAM, a, 256,
                          DS_BAD_DATA_CRC);
    m->track.cursor = 1248;
    disc_track_add_sector(&m->track, 5, 0, 4, 1, DISC_DAM, a, 256,
                          DS_BAD_ID_CRC);
    m->track.cursor = 1560;
    disc_track_add_sector(&m->track, 5, 0, 1, 1, DISC_DAM, b, 256, 0);
    mem_disc_ready(m);
}

#endif
