#ifndef BBC_DISPLAY_H
#define BBC_DISPLAY_H

/* The display type: the end display the picture is made for. The generic type
 * is pure RGB output and costs nothing; the others add scanlines and, where
 * the type calls for it, more, at a cost per field that bbc_cost judges
 * against the host board. */

#include "bbc_scale.h"

typedef enum
{
    BBC_DISPLAY_GENERIC = 0, /* RGB to PAL LCD TV: no scanlines */
    BBC_DISPLAY_RGB_LIGHT,   /* RGB monitor, light scanlines */
    BBC_DISPLAY_RGB_STRONG,  /* RGB monitor, strong scanlines */
    BBC_DISPLAY_COUNT
} bbc_display_t;

typedef struct
{
    const char *ini;       /* the value in acorn.ini */
    const char *menu;      /* the menu text */
    bbc_scanlines_t level; /* dark row brightness */
    unsigned cost_k;       /* extra cycles a field on the busiest field, in k */
    const char *source;    /* where the look and the cost figure come from */
} bbc_display_info_t;

/* The preset of a type; an out of range type gives the strongest. */
const bbc_display_info_t *bbc_display_info(bbc_display_t type);

/* The type named by an acorn.ini value; -1 when it names none. */
int bbc_display_parse(const char *name);

#endif
