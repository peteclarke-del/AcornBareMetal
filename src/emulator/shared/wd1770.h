#ifndef WD1770_H
#define WD1770_H

/* Western Digital WD1770 floppy disc controller of the Master and B+.
 * Discs are sector images of 256-byte sectors: DFS images (.ssd, .dsd) are
 * FM with 10 sectors a track, ADFS images (.adf, .adl) MFM with 16. The
 * chip reads a track made from the image when the head arrives (see
 * disc_image.h), finds sectors by their ID fields, which carry the head's
 * track number, and stores a written sector back into the image. The density
 * selected by the drive control latch must match the image, or no sector is
 * found.
 *
 * The image buffers belong to the caller; writes land in them and set the
 * drive's dirty flag. Time is counted in 2 MHz cycles. Read Track returns
 * the track's bytes from the index; Write Track lays a new track down from
 * the stream. */

#include <stddef.h>
#include <stdint.h>

#include "disc_image.h"

#define WD1770_DRIVES 2
#define WD1770_SECTOR_SIZE 256u
#define WD1770_IDLE UINT64_MAX

typedef struct
{
    uint8_t *data;
    size_t size;
    int sides;
    int tracks;
    int sectors;
    int mfm;
    int writable;
    int dirty;
    int head;
    disc_image_t img;
} wd1770_drive_t;

typedef struct
{
    wd1770_drive_t drive[WD1770_DRIVES];

    uint8_t status;
    uint8_t command;
    uint8_t track;
    uint8_t sector;
    uint8_t data;

    int unit;
    int side;
    int mfm;

    /* Data register accesses with a drive selected, per drive; kept over a
     * reset. io_write is the direction of the last one on each. */
    uint32_t io_count[WD1770_DRIVES];
    uint8_t io_write[WD1770_DRIVES];

    int intrq;
    int drq;
    int type1_status;
    int motor;
    uint64_t motor_idle_at;

    int phase;
    uint64_t due;
    uint64_t give_up;
    int steps_left;
    int step_dir;
    unsigned byte_index;
    unsigned pass; /* reads started, for weak bytes */
    unsigned byte_count;
    uint8_t id[6];
    unsigned sec_index; /* header of the track under the head being served */
    uint8_t end_bits;   /* status the sector in progress ends with */
    int crc_seen;       /* a header with a bad CRC matched the search */

    /* The track under the head of the selected drive, decoded on demand. */
    disc_track_t trk;
    int trk_valid;

    /* As i8271_t: room for a sector image to become a track image. */
    uint8_t *spare[WD1770_DRIVES];
    size_t spare_cap[WD1770_DRIVES];
    int (*convert)(disc_image_t *img);
    int trk_unit;
    int trk_cyl;
    int trk_side;

    /* Write Track: where the next byte lands, and the running CRC. */
    uint32_t fmt_pos;
    uint16_t fmt_crc;
    int fmt_f5;

    /* Commands accepted since reset; read by the auto-boot logic. */
    uint32_t commands;

    /* Time of the last call, and when each drive turns a disc again after
     * the disc was changed. */
    uint64_t last_now;
    uint64_t ready_at[WD1770_DRIVES];
} wd1770_t;

/* wd1770_init clears everything, including the drives. wd1770_reset is the
 * chip's master reset: it stops any command and keeps the discs in place. */
void wd1770_init(wd1770_t *fdc);
void wd1770_reset(wd1770_t *fdc);

/* The machine's clock restarted from zero: forget the change windows, which
 * are in the old time base. */
void wd1770_clock_reset(wd1770_t *fdc);
uint8_t wd1770_read(wd1770_t *fdc, unsigned reg, uint64_t now);
/* The register as stored: no catch-up, no flag cleared. The type I index and
 * track 0 bits, derived from the drive on a real read, are not filled in. */
uint8_t wd1770_peek(const wd1770_t *fdc, unsigned reg);
void wd1770_write(wd1770_t *fdc, unsigned reg, uint8_t value, uint64_t now);
void wd1770_run(wd1770_t *fdc, uint64_t now);

/* Drive control latch outputs: drive select (-1 for none), side and
 * density (non-zero for MFM). */
void wd1770_select(wd1770_t *fdc, int unit, int side, int mfm, uint64_t now);

/* The Plus 3 wires only INTRQ to NMI; DRQ is polled through the status
 * register. */
static inline int wd1770_intrq(const wd1770_t *fdc)
{
    return fdc->intrq != 0;
}

/* The Master and B+ OR INTRQ and DRQ onto NMI. */
static inline int wd1770_nmi(const wd1770_t *fdc)
{
    return fdc->intrq != 0 || fdc->drq != 0;
}

/* Insert an image of one or two sides (two-sided images interleave the
 * sides track by track). A short image reads as zeros past its end and
 * drops writes there. Returns 0, or -1 for a bad drive or geometry. */
int wd1770_insert(wd1770_t *fdc, int drive, uint8_t *data, size_t size,
                  int sides, int sectors, int mfm, int writable);
/* Insert any disc image: a sector image, or tracks from its hooks. */
int wd1770_insert_image(wd1770_t *fdc, int drive, const disc_image_t *img,
                        int writable);
void wd1770_eject(wd1770_t *fdc, int drive);

/* wd1770_insert with the two Acorn formats: DFS (10 sectors a track, FM) or
 * ADFS (16 sectors of 256 bytes, MFM). */
int wd1770_insert_layout(wd1770_t *fdc, int drive, uint8_t *data, size_t size,
                         int sides, int adfs, int writable);

/* See i8271_set_spare. */
void wd1770_set_spare(wd1770_t *fdc, int drive, uint8_t *buf, size_t cap,
                      int (*convert)(disc_image_t *img));

/* Return whether the drive's image was written since the last call, and
 * clear the flag: 0 if not, 1 if so, 2 if so and the image is now a track
 * image in the spare buffer, to be saved as a new file. A bad drive number
 * reads as clean. */
int wd1770_take_dirty(wd1770_t *fdc, int drive);

#endif
