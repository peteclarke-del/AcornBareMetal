#include "elk_sd.h"

#include <string.h>

#define SD64_OUT 0xFC71u
#define SD64_IN 0xFC72u
#define SD128_DATA 0xFC80u
#define SD128_CLOCK 0xFC81u
#define SD128_LOCK 0xFC82u
#define SD128_ID 0xFC83u

static uint8_t card_miso(const elk_sd_t *sd)
{
    return (uint8_t)(sdcard_miso(&sd->spi.card) != 0 ? 0x80u : 0u);
}

void elk_sd_init(elk_sd_t *sd)
{
    memset(sd, 0, sizeof(*sd));
    sd->miso = 0x80u;
}

void elk_sd_reset(elk_sd_t *sd)
{
    sd_spi_reset(&sd->spi);
    if (sd->spi.card_attached != 0)
    {
        sd->miso = card_miso(sd);
    }
}

static int has_engine(const elk_sd_t *sd)
{
    return sd->kind == ELK_SD_128 || sd->kind == ELK_SD_P1;
}

int elk_sd_read(elk_sd_t *sd, uint16_t addr, uint64_t now, int effects,
                uint8_t *value)
{
    if (sd->kind == ELK_SD_64 && addr == SD64_IN)
    {
        *value = sd->miso;
        return 1;
    }
    if (!has_engine(sd))
    {
        return 0;
    }
    switch (addr)
    {
    case SD128_DATA:
        *value = sd_spi_read_data(&sd->spi, now, effects);
        return 1;
    case SD128_CLOCK:
        *value = sd_spi_read_status(&sd->spi, now, effects);
        return 1;
    case SD128_ID:
        *value = 0x80u;
        return sd->kind == ELK_SD_128;
    default:
        return 0;
    }
}

void elk_sd_write(elk_sd_t *sd, uint16_t addr, uint8_t value, uint64_t now)
{
    if (sd->kind == ELK_SD_64 && addr == SD64_OUT &&
        sd->spi.card_attached != 0)
    {
        int miso = sdcard_clock(&sd->spi.card, (value & 2u) != 0u,
                                (value & 1u) != 0u);

        sd->miso = (uint8_t)(miso != 0 ? 0x80u : 0u);
    }
    else if (has_engine(sd))
    {
        if (addr == SD128_DATA)
        {
            sd_spi_write_data(&sd->spi, value, now);
        }
        else if (addr == SD128_CLOCK)
        {
            sd_spi_write_status(&sd->spi, value, now);
        }
        else if (addr == SD128_LOCK && sd->kind == ELK_SD_128)
        {
            sd->lock = value;
        }
    }
}

int elk_sd_attach_card(elk_sd_t *sd, const mmc_backing_t *backing,
                       int writable)
{
    if (sd_spi_attach_card(&sd->spi, backing, writable) != 0)
    {
        return -1;
    }
    sd->miso = card_miso(sd);
    return 0;
}

void elk_sd_detach_card(elk_sd_t *sd)
{
    sd_spi_detach_card(&sd->spi);
    sd->miso = 0x80u;
}
