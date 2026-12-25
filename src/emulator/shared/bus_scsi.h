#ifndef BUS_SCSI_H
#define BUS_SCSI_H

#include <stddef.h>
#include <stdint.h>

#include "bus1m.h"

/* The Acorn SCSI host adapter at &FC40 to &FC44 with a BeebSCSI-style target
 * behind it, for ADFS hard discs: up to eight logical units, each an image of
 * 256-byte sectors. The adapter registers and phases follow the Acorn card as
 * the BeebEm and b-em models implement it.
 *
 *   &FC40  data, with the target selected (reads), or the bus select byte
 *   &FC41  status: bit 7 C/D, 6 I/O, 5 REQ, 4 IRQ, 1 BSY, 0 MSG
 *   &FC42  data, deselecting
 *   &FC43  write: bit 0 arms the REQ interrupt
 *   &FC44  jukebox select, ignored
 *
 * A command's logical unit is bits 7 to 5 of its second byte. */

#define BUS_SCSI_LUNS 8
#define BUS_SCSI_SECTOR 256u

/* An image's backing store. Callbacks return 0, BUS_SCSI_BUSY when the data is
 * not ready and the same call will be repeated, or -1. */
#define BUS_SCSI_BUSY 1

typedef struct
{
    void *ctx;
    int (*read)(void *ctx, uint64_t offset, uint8_t *buf, size_t len);
    int (*write)(void *ctx, uint64_t offset, const uint8_t *buf, size_t len);
    uint64_t size;
    void (*close)(void *ctx);   /* when the unit goes; may be NULL */
} bus_scsi_backing_t;

/* The geometry block of a .dsc file, as MODE SENSE returns it. */
#define BUS_SCSI_DSC_SIZE 33u

typedef struct bus_scsi bus_scsi_t;

bus_scsi_t *bus_scsi_create(void);
void bus_scsi_destroy(bus_scsi_t *s);

/* Fit an image as a logical unit. 'dsc' is the geometry file, or NULL to
 * derive one from the size; fewer than 22 bytes of it is refused. Returns 0,
 * or -1 for a bad unit, a size under a sector or a bad geometry. */
int bus_scsi_attach(bus_scsi_t *s, unsigned lun, const bus_scsi_backing_t *b,
                    const uint8_t *dsc, size_t dsc_size, int writable);
int bus_scsi_units(const bus_scsi_t *s);

/* The registry entry; destroying the registry destroys s. */
void bus_scsi_device(bus_scsi_t *s, bus1m_device_t *out);

#endif
