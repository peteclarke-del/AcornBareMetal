#ifndef I8271_H
#define I8271_H

/* Intel 8271 floppy disc controller of the Model B, run in non-DMA mode as
 * Acorn DFS uses it. Discs are sector images (.ssd, .dsd) of 10 sectors of
 * 256 bytes per track, turned into the track under the head (disc_image.h)
 * and found by their ID fields. The image buffers belong to the caller;
 * writes land in them and set the drive's dirty flag. Time is counted in 2 MHz cycles. */

#include <stddef.h>
#include <stdint.h>

#include "disc_image.h"

#define I8271_DRIVES 2
#define I8271_SECTORS 10
#define I8271_SECTOR_SIZE 256u
#define I8271_TRACK_SIZE (I8271_SECTORS * I8271_SECTOR_SIZE)
#define I8271_IDLE UINT64_MAX

typedef struct
{
    uint8_t *data;
    size_t size;
    int sides;
    int tracks;
    int writable;
    int dirty;
    int head;
    disc_image_t img;
} i8271_drive_t;

typedef struct
{
    i8271_drive_t drive[I8271_DRIVES];

    uint8_t status;
    uint8_t result;
    uint8_t data;
    uint8_t command;
    uint8_t params[5];
    int param_count;
    int params_needed;

    uint8_t special[0x40];
    uint8_t step_rate;
    uint8_t settle;

    int phase;
    uint64_t due;
    /* Data register transfers per drive, kept over a reset, and the
     * direction of the last on each. */
    uint32_t io_count[I8271_DRIVES];
    uint8_t io_write[I8271_DRIVES];

    int unit;
    int side;
    int track;
    int sector;
    int sectors_left;
    unsigned sector_bytes;
    unsigned byte_index;
    unsigned pass; /* reads started, for weak bytes */
    uint8_t format_ids[DISC_MAX_SECTORS][4];
    unsigned format_n;
    unsigned sec_index; /* header of the sector being served */
    uint8_t sec_result; /* result the sector in progress ends the command with */

    /* The track under the head of the selected drive, decoded on demand. */
    disc_track_t trk;
    int trk_valid;

    /* Room per drive for a sector image to become a track image in, and
     * the conversion to use (see i8271_set_spare). */
    uint8_t *spare[I8271_DRIVES];
    size_t spare_cap[I8271_DRIVES];
    int (*convert)(disc_image_t *img);
    int trk_unit;
    int trk_cyl;
    int trk_side;

    /* Disc commands started since reset; read by the auto-boot logic. */
    uint32_t commands;

    /* Time of the last call, and when each drive is ready again after its
     * disc was changed. A change also latches the drive not ready in the
     * drive status until a Read Drive Status has reported it, as the chip
     * does, so a program sees a change however long it waits to look. */
    uint64_t last_now;
    uint64_t ready_at[I8271_DRIVES];
    uint8_t changed[I8271_DRIVES];
    /* Commands the chip does not carry out, and the last one's code. Kept
     * over a reset. */
    uint32_t unhandled;
    uint8_t unhandled_cmd;
} i8271_t;

/* i8271_init clears everything, including the drives. i8271_reset is the
 * chip's reset line: it stops any command and keeps the discs in place. */
void i8271_init(i8271_t *fdc);
void i8271_reset(i8271_t *fdc);

/* The machine's clock restarted from zero: forget the change windows, which
 * are in the old time base. */
void i8271_clock_reset(i8271_t *fdc);

uint8_t i8271_read(i8271_t *fdc, unsigned reg, uint64_t now);
/* The register as the last read or run left it: no catch-up, no flag cleared. */
uint8_t i8271_peek(const i8271_t *fdc, unsigned reg);
void i8271_write(i8271_t *fdc, unsigned reg, uint8_t value, uint64_t now);
void i8271_run(i8271_t *fdc, uint64_t now);

/* Status register bit that drives the INT output. */
#define I8271_ST_INT 0x08u

/* High while the INT output is asserted; the Model B wires it to NMI. */
static inline int i8271_irq(const i8271_t *fdc)
{
    return (fdc->status & I8271_ST_INT) != 0u;
}

/* Insert an image of one or two sides (two-sided images interleave the
 * sides track by track, as .dsd files do). A short image reads as zeros
 * past its end and drops writes there, so pad it to its full size before
 * inserting it writable. Returns 0, or -1 for a bad drive or side count. */
int i8271_insert(i8271_t *fdc, int drive, uint8_t *data, size_t size,
                 int sides, int writable);
/* Insert any FM disc image: a sector image, or tracks from its hooks. */
int i8271_insert_image(i8271_t *fdc, int drive, const disc_image_t *img,
                       int writable);
void i8271_eject(i8271_t *fdc, int drive);

/* Let a sector image in the drive become a track image in buf when a write
 * gives it a track it cannot hold (a format to another shape, a deleted
 * mark, a bad CRC). The conversion is convert(img), which builds the track
 * image in img->spare. Applies to discs inserted after the call. */
void i8271_set_spare(i8271_t *fdc, int drive, uint8_t *buf, size_t cap,
                     int (*convert)(disc_image_t *img));

/* Return whether the drive's image was written since the last call, and
 * clear the flag: 0 if not, 1 if so, 2 if so and the image is now a track
 * image in the spare buffer, to be saved as a new file. */
int i8271_take_dirty(i8271_t *fdc, int drive);

#endif
