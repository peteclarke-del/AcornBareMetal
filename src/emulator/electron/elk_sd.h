#ifndef ELK_SD_H
#define ELK_SD_H

/* SD card interfaces on the Electron's edge connector.
 *
 * The ElkSD64 bit-bangs the card through two registers: a write to &FC71
 * drives MOSI on bit 0 and SCLK on bit 1, and bit 7 of &FC72 reads MISO. The
 * card is the shared SD model, backed by the same disc-set volume as the
 * user-port MMC on the BBC. With no card attached MISO stays high.
 *
 * The ElkSD128 has an SPI engine instead: a write to &FC80 sends a byte,
 * most significant bit first, and takes 8 clocks of 4 MHz (bit 0 of &FC81
 * set) or 250 kHz; the byte read back from &FC80 is what the card sent. Bit
 * 0 of &FC81 reads high while the byte is in flight. &FC82 is the lock for
 * its sideways RAM banks 6 and 7 and &FC83 reads &80. Time is counted in
 * 2 MHz ticks and the engine runs when a register is touched. The ElkSD
 * Plus 1 cartridge has the same engine without the lock and the ID. */

#include <stdint.h>

#include "mmc_volume.h"
#include "sdcard.h"

typedef enum
{
    ELK_SD_NONE,
    ELK_SD_64,
    ELK_SD_128,
    ELK_SD_P1
} elk_sd_kind_t;

typedef struct
{
    elk_sd_kind_t kind;
    int card_attached;
    mmc_volume_t vol;
    sdcard_t card;
    uint8_t miso;           /* last level of MISO, as bit 7 */

    uint8_t out, in;        /* SPI engine: byte being sent, last byte received */
    uint8_t fast;           /* clock select, &FC81 bit 0 */
    uint8_t lock;           /* &FC82 */
    int busy;
    uint64_t done;          /* tick the byte in flight completes */
} elk_sd_t;

void elk_sd_init(elk_sd_t *sd);
void elk_sd_reset(elk_sd_t *sd);

/* Returns non-zero and sets *value when the interface claims the address.
 * 'effects' is zero for a debugger peek. */
int elk_sd_read(elk_sd_t *sd, uint16_t addr, uint64_t now, int effects,
                uint8_t *value);
void elk_sd_write(elk_sd_t *sd, uint16_t addr, uint8_t value, uint64_t now);

int elk_sd_attach_card(elk_sd_t *sd, const mmc_backing_t *backing,
                       int writable);
void elk_sd_detach_card(elk_sd_t *sd);

#endif
