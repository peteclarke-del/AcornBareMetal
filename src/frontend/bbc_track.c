#include "bbc_track.h"

void bbc_overlays_init(bbc_overlays_t *o)
{
    for (unsigned i = 0; i < BBC_OVERLAY_COUNT; i++) {
        o->gen[i] = 1u;
    }
}

void bbc_overlays_bump(bbc_overlays_t *o, bbc_overlay_t kind)
{
    o->gen[kind]++;
}

void bbc_track_init(bbc_track_t *t)
{
    t->seen = 0;
    t->sig = 0;
    t->valid = 0;
    for (unsigned i = 0; i < BBC_OVERLAY_COUNT; i++) {
        t->applied[i] = 0;
    }
}

void bbc_track_invalidate(bbc_track_t *t)
{
    bbc_track_init(t);
}

int bbc_track_plan(const bbc_track_t *t, uint32_t sig, uint32_t *seen)
{
    *seen = t->seen;
    return !t->valid || t->sig != sig;
}

void bbc_track_done(bbc_track_t *t, uint32_t serial, uint32_t sig)
{
    t->seen = serial;
    t->sig = sig;
    t->valid = 1;
}

int bbc_track_overlay_stale(const bbc_track_t *t, const bbc_overlays_t *o,
                            bbc_overlay_t kind)
{
    return t->applied[kind] != o->gen[kind];
}

void bbc_track_overlay_done(bbc_track_t *t, const bbc_overlays_t *o,
                            bbc_overlay_t kind)
{
    t->applied[kind] = o->gen[kind];
}
