#include "bbc_owl.h"

#include "bbc_owl_art.inc"

int bbc_owl_width(void)
{
    return OWL_ART_WIDTH;
}

int bbc_owl_height(void)
{
    return OWL_ART_HEIGHT;
}

const unsigned char *bbc_owl_pixels(void)
{
    return k_owl;
}
