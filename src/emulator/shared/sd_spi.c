#include "sd_spi.h"

/* A byte takes 16 half-clocks of 8 MHz or of 500 kHz. */
#define BYTE_TICKS_FAST 4u
#define BYTE_TICKS_SLOW 64u

void sd_spi_reset(sd_spi_t *s)
{
    s->busy = 0;
    if (s->card_attached != 0)
    {
        sdcard_abort(&s->card);
    }
}

/* Send the byte in flight and take in the card's answer. */
static void finish_byte(sd_spi_t *s)
{
    uint8_t in = 0;

    for (int bit = 7; bit >= 0; bit--)
    {
        int mosi = (s->out >> bit) & 1;
        int miso = s->card_attached != 0 ? sdcard_clock(&s->card, 0, mosi) : 1;

        in = (uint8_t)((in << 1) | (miso != 0));
        if (s->card_attached != 0)
        {
            (void)sdcard_clock(&s->card, 1, mosi);
        }
    }
    s->in = in;
    s->busy = 0;
}

static void run(sd_spi_t *s, uint64_t now)
{
    if (s->busy != 0 && now >= s->done)
    {
        finish_byte(s);
    }
}

uint8_t sd_spi_read_data(sd_spi_t *s, uint64_t now, int effects)
{
    if (effects != 0)
    {
        run(s, now);
    }
    return s->in;
}

uint8_t sd_spi_read_status(sd_spi_t *s, uint64_t now, int effects)
{
    if (effects != 0)
    {
        run(s, now);
    }
    return (uint8_t)(s->busy != 0 && now < s->done ? 1u : 0u);
}

void sd_spi_write_data(sd_spi_t *s, uint8_t value, uint64_t now)
{
    run(s, now);
    s->out = value;
    s->busy = 1;
    s->done = now + (s->fast != 0u ? BYTE_TICKS_FAST : BYTE_TICKS_SLOW);
}

void sd_spi_write_status(sd_spi_t *s, uint8_t value, uint64_t now)
{
    run(s, now);
    s->fast = value & 1u;
}

int sd_spi_attach_card(sd_spi_t *s, const mmc_backing_t *backing, int writable)
{
    sdcard_dev_t dev;

    if (mmc_volume_init(&s->vol, backing) != 0)
    {
        return -1;
    }
    mmc_volume_device(&s->vol, &dev);
    dev.write_protect = writable == 0;
    sdcard_init(&s->card, &dev);
    s->card_attached = 1;
    return 0;
}

void sd_spi_detach_card(sd_spi_t *s)
{
    s->card_attached = 0;
}
