#ifndef SD_SPI_H
#define SD_SPI_H

/* Byte-wide SPI engine in front of the SD card model, as the ElkSD128, the
 * ElkSD Plus 1 and the MasterSD have it: a write to the data register sends
 * a byte most significant bit first and takes 8 clocks of 4 MHz (fast) or
 * 250 kHz; the byte read back is what the card sent. The status register
 * reads 1 while the byte is in flight and 0 when it is done; bit 0 of a
 * write to it selects the fast clock. Time is counted in 2 MHz ticks and
 * the engine runs when a register is touched. The card is the shared SD
 * model on the disc-set volume of the user-port MMC. */

#include <stdint.h>

#include "mmc_volume.h"
#include "sdcard.h"

typedef struct
{
    int card_attached;
    mmc_volume_t vol;
    sdcard_t card;
    uint8_t out, in; /* byte being sent, last byte received */
    uint8_t fast;    /* clock select */
    int busy;
    uint64_t done;   /* tick the byte in flight completes */
} sd_spi_t;

void sd_spi_reset(sd_spi_t *s);

/* 'effects' is zero for a debugger peek, which does not finish a byte. */
uint8_t sd_spi_read_data(sd_spi_t *s, uint64_t now, int effects);
uint8_t sd_spi_read_status(sd_spi_t *s, uint64_t now, int effects);
void sd_spi_write_data(sd_spi_t *s, uint8_t value, uint64_t now);
void sd_spi_write_status(sd_spi_t *s, uint8_t value, uint64_t now);

int sd_spi_attach_card(sd_spi_t *s, const mmc_backing_t *backing,
                       int writable);
void sd_spi_detach_card(sd_spi_t *s);

#endif
