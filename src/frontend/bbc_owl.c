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

const char *bbc_owl_line(int row)
{
    return row >= 0 && row < OWL_ART_HEIGHT ? k_owl[row] : "";
}
