#ifndef BBC_REPORT_H
#define BBC_REPORT_H

#include "bbc_menu.h"
#include <stddef.h>
#include <stdint.h>

/* The problems as a page of the menu's text and cell grids: a title row, the
 * wrapped problems from page (counted from 0) and a hint row at the foot.
 * Every row is padded with spaces. Returns the number of pages. */
size_t bbc_report_layout(char text[BBC_MENU_ROWS][BBC_MENU_COLS + 1],
                         uint8_t cell[BBC_MENU_ROWS][BBC_MENU_COLS],
                         const char *title, size_t page, const char *hint);

/* The page for a card with no usable system ROM: the folders and file names
 * expected for each machine, what was found for the chosen one (the system
 * ROM problems in the list) and the remote display's state. */
void bbc_report_firstrun(char text[BBC_MENU_ROWS][BBC_MENU_COLS + 1],
                         uint8_t cell[BBC_MENU_ROWS][BBC_MENU_COLS],
                         const char *machine, const char *remote);

#endif
