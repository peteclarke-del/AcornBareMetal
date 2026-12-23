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

#define TOKEN_SINGLE 0xFE
#define BUSY_BYTES 4u

static uint16_t crc16(const uint8_t *p, size_t n)
{
    uint16_t crc = 0;

    while (n--)
    {
        crc ^= (uint16_t)(*p++ << 8);
        for (int i = 0; i < 8; i++)
            crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}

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

static void out_busy(sdcard_t *c)
{
    for (unsigned i = 0; i < BUSY_BYTES; i++)
        out_put(c, 0x00);
}

static uint8_t r1(const sdcard_t *c)
{
    return c->idle ? R1_IDLE : 0;
}

/* Gap byte, start token, payload and CRC16 as one queued block. */
static void out_block(sdcard_t *c, const uint8_t *data, size_t len)
{
    uint16_t crc = crc16(data, len);

    out_put(c, 0xFF);
    out_put(c, TOKEN_SINGLE);
    for (size_t i = 0; i < len; i++)
        out_put(c, data[i]);
    out_put(c, (uint8_t)(crc >> 8));
    out_put(c, (uint8_t)crc);
}

/* Queue one data block or an error token. */
static int out_read_block(sdcard_t *c, uint32_t lba)
{
    uint8_t buf[SDCARD_BLOCK];
    int rc;

    if (lba >= c->dev.blocks)
    {
        out_put(c, 0xFF);
        out_put(c, 0x08);
        return -1;
    }
    rc = c->dev.read_block ? c->dev.read_block(c->dev.ctx, lba, buf) : -1;
    if (rc != 0)
    {
        out_put(c, 0xFF);
        out_put(c, 0x01);
        return -1;
    }
    out_block(c, buf, sizeof buf);
    return 0;
}

static void cid(uint8_t *p)
{
    static const uint8_t id[16] = {0x01, 'M', 'M', 'B', 'V', 'D', 'I', 'S',
                                   'K', 0x10, 0x00, 0x00, 0x00, 0x01, 0x6A,
                                   0x01};

    memcpy(p, id, sizeof id);
}

static void csd(const sdcard_t *c, uint8_t *p)
{
    uint32_t size = c->dev.blocks / 1024u;

    size = size ? size - 1 : 0;
    memset(p, 0, 16);
    p[0] = 0x40;
    p[1] = 0x0E;
    p[3] = 0x32;
    p[4] = 0x5B;
    p[5] = 0x59;
    p[7] = (uint8_t)((size >> 16) & 0x3F);
    p[8] = (uint8_t)(size >> 8);
    p[9] = (uint8_t)size;
    p[10] = 0x7F;
    p[11] = 0x80;
    p[12] = 0x0A;
    p[13] = 0x40;
    p[15] = 0x01;
}

static void command(sdcard_t *c)
{
    unsigned idx = c->cmd[0] & 0x3Fu;
    uint32_t arg = ((uint32_t)c->cmd[1] << 24) | ((uint32_t)c->cmd[2] << 16) |
                   ((uint32_t)c->cmd[3] << 8) | c->cmd[4];
    int app = c->app;
    int ready = !c->idle;
    uint8_t blk[16];

    c->app = 0;
    c->read_multi = 0;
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
    case 9:
    case 10:
        if (!ready)
        {
            out_put(c, (uint8_t)(R1_ILLEGAL | R1_IDLE));
            break;
        }
        out_put(c, 0x00);
        if (idx == 9)
            csd(c, blk);
        else
            cid(blk);
        out_block(c, blk, sizeof blk);
        break;
    case 12:
        out_put(c, 0x00);
        out_busy(c);
        break;
    case 17:
    case 18:
        if (!ready)
        {
            out_put(c, (uint8_t)(R1_ILLEGAL | R1_IDLE));
            break;
        }
        if (arg >= c->dev.blocks)
        {
            out_put(c, R1_PARAM);
            break;
        }
        out_put(c, 0x00);
        if (out_read_block(c, arg) == 0 && idx == 18)
        {
            c->read_multi = 1;
            c->next_lba = arg + 1;
        }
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
    if (c->out_pos >= c->out_len * 8u && c->read_multi)
    {
        out_reset(c);
        if (out_read_block(c, c->next_lba++) != 0)
            c->read_multi = 0;
    }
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
