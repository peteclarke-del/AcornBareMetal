#ifndef BBC_OWL_H
#define BBC_OWL_H

/* The owl on the boot screen, drawn from plain text characters. Every line
 * is BBC_OWL_WIDTH characters wide and the owl is symmetrical. */

#define BBC_OWL_WIDTH 28
#define BBC_OWL_HEIGHT 18

#ifdef __cplusplus
extern "C" {
#endif

const char *bbc_owl_line(int row);

#ifdef __cplusplus
}
#endif

#endif
