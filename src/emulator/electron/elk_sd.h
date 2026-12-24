#ifndef ELK_SD_H
#define ELK_SD_H

/* SD card interfaces on the Electron's edge connector.
 *
 * The ElkSD64 bit-bangs the card through two registers: a write to &FC71
 * drives MOSI on bit 0 and SCLK on bit 1, and bit 7 of &FC72 reads MISO. The
 * card is the shared SD model, backed by the same disc-set volume as the
 * user-port MMC on the BBC. With no card attached MISO stays high. */

#include <stdint.h>

#include "mmc_volume.h"
#include "sdcard.h"

typedef enum
{
    ELK_SD_NONE,
    ELK_SD_64
} elk_sd_kind_t;

typedef struct
{
    elk_sd_kind_t kind;
    int card_attached;
    mmc_volume_t vol;
    sdcard_t card;
    uint8_t miso;           /* last level of MISO, as bit 7 */
} elk_sd_t;

void elk_sd_init(elk_sd_t *sd);
void elk_sd_reset(elk_sd_t *sd);

/* Returns non-zero and sets *value when the interface claims the address. */
int elk_sd_read(const elk_sd_t *sd, uint16_t addr, uint8_t *value);
void elk_sd_write(elk_sd_t *sd, uint16_t addr, uint8_t value);

int elk_sd_attach_card(elk_sd_t *sd, const mmc_backing_t *backing,
                       int writable);
void elk_sd_detach_card(elk_sd_t *sd);

#endif
