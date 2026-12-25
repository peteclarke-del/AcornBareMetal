#ifndef TAPE_CSW_H
#define TAPE_CSW_H

/* CSW (Compressed Square Wave) tape images, versions 1 and 2, as a lazy edge
 * generator. Each stored pulse is the time between two transitions, counted
 * in samples; the generator turns the running sample count into 16 MHz ticks.
 * Compression types 1 (run length) and 2 (zlib around the run length data)
 * are read. The pulse count and initial polarity in the header are not
 * needed: only the intervals between edges matter. */

#include <stddef.h>
#include <stdint.h>

typedef struct
{
    const uint8_t *body; /* pulse data */
    size_t len;
    size_t pos;
    uint32_t rate;
    uint64_t samples;
    uint8_t *owned; /* the inflated body of a type 2 file, else NULL */
} tape_csw_t;

/* True when the data starts with the CSW signature. */
int tape_csw_check(const uint8_t *data, size_t size);

/* Parse the header of a CSW held in data (which must outlive c). Returns 0, or
 * -1 with a reason in err. */
int tape_csw_init(tape_csw_t *c, const uint8_t *data, size_t size, char *err,
                  size_t errcap);
void tape_csw_free(tape_csw_t *c);

void tape_csw_rewind(tape_csw_t *c);

/* Produce the next transition time. Returns 0 at the end of the data. */
int tape_csw_next(tape_csw_t *c, uint64_t *edge);

#endif
