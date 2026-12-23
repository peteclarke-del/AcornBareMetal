#include "sdcard.h"

#include <string.h>

enum
{
    IN_IDLE,
    IN_CMD
};

#define R1_IDLE 0x01
#define R1_ILLEGAL 0x04
#define R1_PARAM 0x40

static void out_reset(sdcard_t *c)
{
    c->out_len = 0;
    c->out_pos = 0;
}

static void out_put(sdcard_t *c, uint8_t b)
{
    if (c->out_len < SDCARD_OUT_MAX)
        c->out[c->out_len++] = b;
}

static uint8_t r1(const sdcard_t *c)
{
    return c->idle ? R1_IDLE : 0;
}

static void command(sdcard_t *c)
{
    unsigned idx = c->cmd[0] & 0x3Fu;
    uint32_t arg = ((uint32_t)c->cmd[1] << 24) | ((uint32_t)c->cmd[2] << 16) |
                   ((uint32_t)c->cmd[3] << 8) | c->cmd[4];
    int app = c->app;
    int ready = !c->idle;

    c->app = 0;
    out_reset(c);
    out_put(c, 0xFF);

    if (app)
    {
        if (idx == 41)
        {
            if (c->acmd41_count < 2)
                c->acmd41_count++;
            if (c->acmd41_count >= 2)
                c->idle = 0;
            out_put(c, r1(c));
        }
        else
            out_put(c, (uint8_t)(R1_ILLEGAL | r1(c)));
        return;
    }

    switch (idx)
    {
    case 0:
        c->idle = 1;
        c->acmd41_count = 0;
        out_put(c, R1_IDLE);
        break;
    case 8:
        out_put(c, r1(c));
        out_put(c, 0x00);
        out_put(c, 0x00);
        out_put(c, (uint8_t)(arg >> 8) & 0x0F);
        out_put(c, (uint8_t)arg);
        break;
    case 55:
        c->app = 1;
        out_put(c, r1(c));
        break;
    case 58:
        out_put(c, r1(c));
        out_put(c, c->idle ? 0x00 : 0xC0);
        out_put(c, 0xFF);
        out_put(c, 0x80);
        out_put(c, 0x00);
        break;
    case 16:
        out_put(c, ready ? (arg == SDCARD_BLOCK ? 0x00 : R1_PARAM)
                         : (uint8_t)(R1_ILLEGAL | R1_IDLE));
        break;
    default:
        out_put(c, (uint8_t)(R1_ILLEGAL | r1(c)));
        break;
    }
}

static void rising(sdcard_t *c, int bit)
{
    switch (c->in_state)
    {
    case IN_IDLE:
        if (!bit)
        {
            memset(c->cmd, 0, sizeof c->cmd);
            c->cmd_bits = 1;
            c->in_state = IN_CMD;
        }
        break;

    case IN_CMD:
        if (bit)
            c->cmd[c->cmd_bits >> 3] |= (uint8_t)(0x80u >> (c->cmd_bits & 7u));
        if (++c->cmd_bits == 48)
        {
            c->in_state = IN_IDLE;
            command(c);
        }
        break;
    }
}

static void falling(sdcard_t *c)
{
    if (c->out_pos < c->out_len * 8u)
    {
        unsigned i = c->out_pos++;

        c->miso = (c->out[i >> 3] >> (7u - (i & 7u))) & 1;
    }
    else
        c->miso = 1;
}

void sdcard_reset(sdcard_t *c)
{
    sdcard_dev_t dev = c->dev;

    memset(c, 0, sizeof *c);
    c->dev = dev;
    c->idle = 1;
    c->miso = 1;
}

void sdcard_init(sdcard_t *c, const sdcard_dev_t *dev)
{
    memset(c, 0, sizeof *c);
    c->dev = *dev;
    sdcard_reset(c);
}

int sdcard_clock(sdcard_t *c, int sclk, int mosi)
{
    sclk = sclk != 0;
    if (sclk != c->sclk)
    {
        c->sclk = sclk;
        if (sclk)
            rising(c, mosi != 0);
        else
            falling(c);
    }
    return c->miso;
}

int sdcard_miso(const sdcard_t *c)
{
    return c->miso;
}
