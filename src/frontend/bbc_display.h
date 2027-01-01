#ifndef BBC_DISPLAY_H
#define BBC_DISPLAY_H

/* The display type: the end display the picture is made for. The generic type
 * is pure RGB output and costs nothing; the others add scanlines and, where
 * the type calls for it, more, at a cost per field that bbc_cost judges
 * against the host board. */

#include <stdint.h>

#include "bbc_scale.h"

typedef enum
{
    BBC_DISPLAY_GENERIC = 0, /* RGB to PAL LCD TV: no scanlines */
    BBC_DISPLAY_RGB_LIGHT,   /* RGB monitor, light scanlines */
    BBC_DISPLAY_RGB_STRONG,  /* RGB monitor, strong scanlines */
    BBC_DISPLAY_MONO_GREEN,  /* P1 phosphor monochrome monitor */
    BBC_DISPLAY_MONO_AMBER,  /* P3 phosphor monochrome monitor */
    BBC_DISPLAY_MONO_WHITE,  /* P4 phosphor monochrome monitor */
    BBC_DISPLAY_COUNT
} bbc_display_t;

typedef struct
{
    const char *ini;       /* the value in acorn.ini */
    const char *menu;      /* the menu text */
    bbc_scanlines_t level; /* dark row brightness */
    uint32_t tint;         /* 0xRRGGBB of full brightness; 0 for colour */
    unsigned cost_k;       /* extra cycles a field on the busiest field, in k */
    const char *source;    /* where the look and the cost figure come from */
} bbc_display_info_t;

/* The preset of a type; an out of range type gives the generic one. */
const bbc_display_info_t *bbc_display_info(bbc_display_t type);

/* The colour a physical colour (0xRRGGBB) shows as on this type: itself on a
 * colour display, else its luminance (ITU-R BT.601 weights) in the tint. The
 * eight colours are mapped once, so a monochrome type adds no work per pixel. */
uint32_t bbc_display_rgb(bbc_display_t type, uint32_t rgb);

/* The type named by an acorn.ini value (any letter case); -1 when it names
 * none. */
int bbc_display_parse(const char *name);

#endif
