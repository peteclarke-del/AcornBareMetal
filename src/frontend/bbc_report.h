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

#endif
