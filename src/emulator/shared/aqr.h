#ifndef AQR_H
#define AQR_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* P.R.E.S. AQR cartridge: 256K of RAM in 16 pages of 16K. A write to &FCFC
 * picks the page, &FCFD unlocks writes and &FCFE locks them. Both of the
 * cartridge's banks show the selected page. The machine keeps the two banks
 * as a copy of that page and writes through to them and to the store. */

#define AQR_PAGE 0x4000u
#define AQR_SIZE (16u * AQR_PAGE)

typedef struct
{
    uint8_t *store;
    uint8_t reg;   /* the byte last written to &FCFC; the low 4 bits count */
    uint8_t first; /* the first of the two banks, plus 1; 0 when not fitted */
} aqr_t;

static inline int aqr_fit(aqr_t *a, int first_bank)
{
    if (a->store == NULL)
    {
        a->store = (uint8_t *)calloc(1, AQR_SIZE);
        if (a->store == NULL)
        {
            return -1;
        }
    }
    a->first = (uint8_t)(first_bank + 1);
    return 0;
}

static inline int aqr_has(const aqr_t *a, int bank)
{
    return a->first != 0u && (bank == a->first - 1 || bank == a->first);
}

static inline uint8_t *aqr_page(const aqr_t *a)
{
    return a->store + (size_t)(a->reg & 0x0Fu) * AQR_PAGE;
}

/* Copy the selected page into both banks; win is the first bank's 16K. */
static inline void aqr_load(const aqr_t *a, uint8_t *win)
{
    memcpy(win, aqr_page(a), AQR_PAGE);
    memcpy(win + AQR_PAGE, aqr_page(a), AQR_PAGE);
}

/* A write into either bank. */
static inline void aqr_poke(aqr_t *a, uint8_t *win, unsigned off, uint8_t v)
{
    aqr_page(a)[off] = v;
    win[off] = v;
    win[AQR_PAGE + off] = v;
}

#endif
