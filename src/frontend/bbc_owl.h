#ifndef BBC_OWL_H
#define BBC_OWL_H

/* The owl on the boot screen. The picture is src/frontend/owl.png; the build
 * runs tools/owl_to_c.py to make the table from it. */

#ifdef __cplusplus
extern "C" {
#endif

int bbc_owl_width(void);
int bbc_owl_height(void);
/* The brightness of each pixel, 0 for background to 255, bbc_owl_width()
 * to a row from the top left. */
const unsigned char *bbc_owl_pixels(void);

#ifdef __cplusplus
}
#endif

#endif
