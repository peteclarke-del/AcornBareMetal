#ifndef DISC_HFE_H
#define DISC_HFE_H

/* HxC floppy emulator images (.hfe): a header, a table of tracks, and each
 * track as the cell stream of both sides, 256 bytes of one side then 256 of
 * the other. Cells are stored first-in-time in the low bit. Only the 250 kbit/s
 * (double density) rate is read: FM and MFM tracks of a turn at 300 rpm.
 *
 * Version 3 files (signature HXCHFEV3) add opcodes to the stream: F0 nop, F1
 * index (the track starts here), F2 bit rate (the next byte, ignored), F3 skip
 * (the low cells of the next byte, as many as the byte after F3 says), F4
 * random (the next byte is a weak byte). Weak bytes are flagged DT_WEAK. A
 * track written back is plain cells padded with nops.
 *
 * The file buffer belongs to the caller; a written track is re-encoded into
 * the space the track already has, so the buffer never moves. Loading and
 * storing a track work in static buffers: one thread at a time may use
 * them. */

#include <stddef.h>
#include <stdint.h>

#include "disc_image.h"

#define DISC_HFE 2

/* Cells of one turn of one side. */
#define DISC_HFE_FM_CELLS 50000u
#define DISC_HFE_MFM_CELLS 100000u

/* Set img up over an HFE file. Returns 0, or -1 if the file is not one this
 * reads (signature, size, encoding, track length). */
int disc_hfe_open(disc_image_t *img, uint8_t *data, size_t size);

/* Bytes a blank file of the given geometry takes, and a blank file in buf
 * (tracks of gap bytes). Returns the size, or 0 if cap is too small or the
 * geometry is outside 1 to 84 tracks and 1 or 2 sides. */
size_t disc_hfe_size(int tracks, int sides, int enc);
size_t disc_hfe_create(uint8_t *buf, size_t cap, int tracks, int sides,
                       int enc);

/* A convert hook for a sector image (see disc_image_t): rebuild it as an HFE
 * file in img->spare, one track per track, and turn img into that. Returns 0,
 * or -1 if there is no spare buffer of disc_hfe_size bytes. */
int disc_hfe_convert(disc_image_t *img);

#endif
