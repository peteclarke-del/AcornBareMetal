#ifndef DISC_TRACK_H
#define DISC_TRACK_H

/* One track of a floppy disc as the controllers see it: the data bytes after
 * clock removal, in order from the index hole, with a flag byte for each.
 * Address marks are flagged DT_MARK (the missing-clock byte: the mark itself
 * in FM, each A1 of a mark in MFM). Bytes that read differently on each pass
 * are flagged DT_WEAK. disc_track_scan finds the sector headers and data
 * fields; both disc chips search that list as the track turns.
 *
 * A bitcell or flux source fills a track in this form. */

#include <stddef.h>
#include <stdint.h>

#define DISC_FM 0
#define DISC_MFM 1

#define DISC_TRACK_MAX 8192u
#define DISC_MAX_SECTORS 32

/* Bytes in one turn of a 300 rpm disc at 125 kbit/s of FM and 250 kbit/s of
 * MFM data. */
#define DISC_FM_LEN 3125u
#define DISC_MFM_LEN 6250u

#define DT_MARK 0x01u
#define DT_WEAK 0x02u

/* Address mark bytes. */
#define DISC_IDAM 0xFEu
#define DISC_DAM 0xFBu
#define DISC_DDAM 0xF8u

/* Sector options for disc_track_add_sector. */
#define DS_BAD_ID_CRC 0x01u
#define DS_BAD_DATA_CRC 0x02u
#define DS_NO_DATA 0x04u

typedef struct
{
    uint32_t id_pos;   /* the mark byte of the header */
    uint32_t dam_pos;  /* the mark byte of the data field, 0 if none */
    uint8_t c, h, r, n;
    uint8_t id_crc_ok;
    uint8_t data_crc_ok;
    uint8_t deleted;
    uint32_t data_len; /* bytes recorded before the CRC, may be short of 128<<n */
} disc_idam_t;

typedef struct
{
    int enc;
    uint32_t len;
    uint8_t bytes[DISC_TRACK_MAX];
    uint8_t flags[DISC_TRACK_MAX];
    int nsec;
    disc_idam_t sec[DISC_MAX_SECTORS];
    uint32_t cursor; /* where the builder writes next */
} disc_track_t;

/* CCITT CRC as the chips compute it, from 0xFFFF. */
uint16_t disc_crc_step(uint16_t crc, uint8_t value);

/* An empty track of one turn: gap bytes, no sectors. */
void disc_track_clear(disc_track_t *t, int enc);

/* Builder. disc_track_put writes count copies of a byte at the cursor and
 * advances it, stopping at the end of the track. disc_track_pad_to fills with
 * the gap byte up to a position. disc_track_add_sector writes sync, header,
 * gap 2, data field (the data mark in DISC_DAM or DISC_DDAM, 128<<n bytes
 * taken from data, zero filled past datalen) and gap 3, with CRCs, and
 * returns 0, or -1 if it does not fit. */
void disc_track_put(disc_track_t *t, uint8_t value, unsigned flags,
                    unsigned count);
void disc_track_pad_to(disc_track_t *t, uint32_t pos);
int disc_track_add_sector(disc_track_t *t, uint8_t c, uint8_t h, uint8_t r,
                          uint8_t n, uint8_t dam, const uint8_t *data,
                          size_t datalen, unsigned options);

/* Rebuild t->sec from the byte stream. */
void disc_track_scan(disc_track_t *t);

/* Recompute the CRC after the data field of sector i and mark it good. */
void disc_track_seal_data(disc_track_t *t, int i);

/* The byte at pos as a read on the given pass sees it: a DT_WEAK byte comes
 * back changed, differently on each pass. */
uint8_t disc_track_byte(const disc_track_t *t, uint32_t pos, unsigned pass);

/* The first header at or after a byte position, wrapping past the end of the
 * track; -1 if the track has none. */
int disc_track_next_idam(const disc_track_t *t, uint32_t pos);

/* Bitcell streams, as HFE stores them: cell i is bit i & 7 of byte i >> 3,
 * clock and data cells alternating, MFM or FM. disc_track_from_cells decodes
 * nbits cells into t (marks found by their missing clocks, the scan done),
 * returning 0, or -1 if the stream is empty or too long for a track.
 * disc_track_to_cells encodes t and then gap bytes up to cap_bits cells,
 * returning the cells written, a multiple of 16. */
int disc_track_from_cells(disc_track_t *t, const uint8_t *bits, uint32_t nbits,
                          int enc);
uint32_t disc_track_to_cells(const disc_track_t *t, uint8_t *bits,
                             uint32_t cap_bits);

/* Raw flux sources (SCP, KryoFlux, Greaseweazle) are not decoded yet. */
int disc_flux_decode(disc_track_t *t, int enc, const uint8_t *flux,
                     size_t size);

#endif
