#include "elk_sd.h"

#include <string.h>

#define SD64_OUT 0xFC71u
#define SD64_IN 0xFC72u
#define SD128_DATA 0xFC80u
#define SD128_CLOCK 0xFC81u
#define SD128_LOCK 0xFC82u
#define SD128_ID 0xFC83u

void elk_sd_init(elk_sd_t *sd)
{
    memset(sd, 0, sizeof(*sd));
    sd->miso = 0x80u;
}

void elk_sd_reset(elk_sd_t *sd)
{
    sd->busy = 0;
    if (sd->card_attached != 0)
    {
        sdcard_abort(&sd->card);
        sd->miso = (uint8_t)(sdcard_miso(&sd->card) != 0 ? 0x80u : 0u);
    }
}

/* A byte takes 16 half-clocks of 8 MHz or of 500 kHz. */
#define BYTE_TICKS_FAST 4u
#define BYTE_TICKS_SLOW 64u

/* Send the byte in flight and take in the card's answer. */
static void finish_byte(elk_sd_t *sd)
{
    uint8_t in = 0;

    for (int bit = 7; bit >= 0; bit--)
    {
        int mosi = (sd->out >> bit) & 1;
        int miso = sd->card_attached != 0
                       ? sdcard_clock(&sd->card, 0, mosi)
                       : 1;

        in = (uint8_t)((in << 1) | (miso != 0));
        if (sd->card_attached != 0)
        {
            (void)sdcard_clock(&sd->card, 1, mosi);
        }
    }
    sd->in = in;
    sd->busy = 0;
}

static void run(elk_sd_t *sd, uint64_t now)
{
    if (sd->busy != 0 && now >= sd->done)
    {
        finish_byte(sd);
    }
}

int elk_sd_read(elk_sd_t *sd, uint16_t addr, uint64_t now, int effects,
                uint8_t *value)
{
    if (sd->kind == ELK_SD_64 && addr == SD64_IN)
    {
        *value = sd->miso;
        return 1;
    }
    if (sd->kind != ELK_SD_128 && sd->kind != ELK_SD_P1)
    {
        return 0;
    }
    if (effects != 0)
    {
        run(sd, now);
    }
    switch (addr)
    {
    case SD128_DATA:
        *value = sd->in;
        return 1;
    case SD128_CLOCK:
        *value = (uint8_t)(sd->busy != 0 && now < sd->done ? 1u : 0u);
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
    if (sd->kind == ELK_SD_64 && addr == SD64_OUT && sd->card_attached != 0)
    {
        int miso = sdcard_clock(&sd->card, (value & 2u) != 0u,
                                (value & 1u) != 0u);

        sd->miso = (uint8_t)(miso != 0 ? 0x80u : 0u);
    }
    else if (sd->kind == ELK_SD_128 || sd->kind == ELK_SD_P1)
    {
        run(sd, now);
        if (addr == SD128_DATA)
        {
            sd->out = value;
            sd->busy = 1;
            sd->done = now + (sd->fast != 0u ? BYTE_TICKS_FAST
                                             : BYTE_TICKS_SLOW);
        }
        else if (addr == SD128_CLOCK)
        {
            sd->fast = value & 1u;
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
