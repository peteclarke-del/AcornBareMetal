#ifndef BBC_OWL_H
#define BBC_OWL_H

/* The owl on the boot screen. The picture is src/frontend/owl.txt, drawn in
 * shade characters; tools/owl_to_c.py makes the table from it. Every line is
 * bbc_owl_width() cells wide, and a cell is a space or a digit '1' to
 * BBC_OWL_SHADES: its brightness in quarters. A cell is twice as tall as it
 * is wide. */

#define BBC_OWL_SHADES 4

#ifdef __cplusplus
extern "C" {
#endif

int bbc_owl_width(void);
int bbc_owl_height(void);
/* Row 0 is the top. A row outside the picture is the empty string. */
const char *bbc_owl_line(int row);

#ifdef __cplusplus
}
#endif

#endif
