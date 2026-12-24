#include "elk_sd.h"

#include <string.h>

#define SD64_OUT 0xFC71u
#define SD64_IN 0xFC72u

void elk_sd_init(elk_sd_t *sd)
{
    memset(sd, 0, sizeof(*sd));
    sd->miso = 0x80u;
}

void elk_sd_reset(elk_sd_t *sd)
{
    if (sd->card_attached != 0)
    {
        sdcard_abort(&sd->card);
        sd->miso = (uint8_t)(sdcard_miso(&sd->card) != 0 ? 0x80u : 0u);
    }
}

int elk_sd_read(const elk_sd_t *sd, uint16_t addr, uint8_t *value)
{
    if (sd->kind == ELK_SD_64 && addr == SD64_IN)
    {
        *value = sd->miso;
        return 1;
    }
    return 0;
}

void elk_sd_write(elk_sd_t *sd, uint16_t addr, uint8_t value)
{
    if (sd->kind == ELK_SD_64 && addr == SD64_OUT && sd->card_attached != 0)
    {
        int miso = sdcard_clock(&sd->card, (value & 2u) != 0u,
                                (value & 1u) != 0u);

        sd->miso = (uint8_t)(miso != 0 ? 0x80u : 0u);
    }
}

int elk_sd_attach_card(elk_sd_t *sd, const mmc_backing_t *backing,
                       int writable)
{
    sdcard_dev_t dev;

    if (mmc_volume_init(&sd->vol, backing) != 0)
    {
        return -1;
    }
    mmc_volume_device(&sd->vol, &dev);
    dev.write_protect = writable == 0;
    sdcard_init(&sd->card, &dev);
    sd->card_attached = 1;
    sd->miso = (uint8_t)(sdcard_miso(&sd->card) != 0 ? 0x80u : 0u);
    return 0;
}

void elk_sd_detach_card(elk_sd_t *sd)
{
    sd->card_attached = 0;
    sd->miso = 0x80u;
}
