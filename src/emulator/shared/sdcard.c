#include "sdcard.h"

#include <string.h>

enum
{
    IN_IDLE,
    IN_CMD,
    IN_TOKEN,
    IN_DATA,
    IN_BUSY
};

enum
{
    PEND_NONE,
    PEND_READ,
    PEND_WRITE
};

#define R1_IDLE 0x01
#define R1_ILLEGAL 0x04
#define R1_PARAM 0x40

#define TOKEN_SINGLE 0xFE
#define TOKEN_MULTI 0xFC
#define TOKEN_STOP 0xFD

#define DATA_ACCEPTED 0x05
#define DATA_WRITE_ERROR 0x0D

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

/* Queue one data block or an error token; SDCARD_BUSY queues nothing and
 * the read is tried again at the next byte boundary. */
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
    if (rc == SDCARD_BUSY)
        return SDCARD_BUSY;
    if (rc != 0)
    {
        out_put(c, 0xFF);
        out_put(c, 0x01);
        return -1;
    }
    out_block(c, buf, sizeof buf);
    c->io_count++;
    c->io_write = 0;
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
    c->write_multi = 0;
    c->pend = PEND_NONE;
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
        c->pend = PEND_READ;
        c->pend_lba = arg;
        c->gap = 0;
        if (idx == 18)
        {
            c->read_multi = 1;
            c->next_lba = arg + 1;
        }
        break;
    case 24:
    case 25:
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
        c->next_lba = arg;
        c->write_multi = idx == 25;
        c->in_state = IN_TOKEN;
        c->tok_bits = 0;
        break;
    default:
        out_put(c, (uint8_t)(R1_ILLEGAL | r1(c)));
        break;
    }
}

/* Commit the received block. SDCARD_BUSY accepts it and holds the line low
 * until the store has taken it. */
static int write_commit(sdcard_t *c)
{
    if (c->dev.write_protect || !c->dev.write_block ||
        c->next_lba >= c->dev.blocks)
        return -1;
    c->io_count++;
    c->io_write = 1;
    return c->dev.write_block(c->dev.ctx, c->next_lba, c->wbuf);
}

static void write_finish(sdcard_t *c)
{
    c->next_lba++;
    if (c->write_multi)
    {
        c->in_state = IN_TOKEN;
        c->tok_bits = 0;
    }
    else
        c->in_state = IN_IDLE;
}

static void write_done(sdcard_t *c)
{
    int rc = write_commit(c);

    out_reset(c);
    if (rc == SDCARD_BUSY)
    {
        out_put(c, DATA_ACCEPTED);
        c->pend = PEND_WRITE;
        c->gap = 0;
        c->in_state = IN_BUSY;
        return;
    }
    out_put(c, rc == 0 ? DATA_ACCEPTED : DATA_WRITE_ERROR);
    out_busy(c);
    if (rc != 0)
    {
        c->write_multi = 0;
        c->next_lba++;
        c->in_state = IN_IDLE;
        return;
    }
    write_finish(c);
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

    case IN_TOKEN:
        /* Bytes are framed from the end of the command or the last block. */
        c->tok = (uint8_t)((c->tok << 1) | bit);
        if (++c->tok_bits < 8)
            break;
        c->tok_bits = 0;
        if ((c->tok == TOKEN_SINGLE && !c->write_multi) ||
            (c->tok == TOKEN_MULTI && c->write_multi))
        {
            c->in_state = IN_DATA;
            c->shift = 0;
            c->shift_bits = 0;
            c->wcount = 0;
        }
        else if (c->tok == TOKEN_STOP && c->write_multi)
        {
            c->write_multi = 0;
            c->in_state = IN_IDLE;
            out_reset(c);
            out_busy(c);
        }
        else if ((c->tok & 0xC0u) == 0x40u)
        {
            /* A command byte: the host gave up on the write. */
            c->write_multi = 0;
            memset(c->cmd, 0, sizeof c->cmd);
            c->cmd[0] = c->tok;
            c->cmd_bits = 8;
            c->in_state = IN_CMD;
        }
        break;

    case IN_BUSY:
        break;

    case IN_DATA:
        c->shift = (uint8_t)((c->shift << 1) | bit);
        if (++c->shift_bits == 8)
        {
            c->shift_bits = 0;
            c->wbuf[c->wcount++] = c->shift;
            if (c->wcount == sizeof c->wbuf)
                write_done(c);
        }
        break;
    }
}

/* Tried at each byte boundary once the queued bytes are out. */
static void service(sdcard_t *c)
{
    if (c->pend == PEND_READ)
    {
        int rc;

        out_reset(c);
        rc = out_read_block(c, c->pend_lba);

        if (rc == SDCARD_BUSY)
            return;
        c->pend = PEND_NONE;
        if (rc != 0)
            c->read_multi = 0;
    }
    else if (c->pend == PEND_WRITE)
    {
        int rc = write_commit(c);

        if (rc == SDCARD_BUSY)
            return;
        out_reset(c);
        c->pend = PEND_NONE;
        if (rc != 0)
        {
            c->write_multi = 0;
            c->next_lba++;
            c->in_state = IN_IDLE;
            out_busy(c);
            return;
        }
        out_busy(c);
        write_finish(c);
    }
    else if (c->read_multi)
    {
        c->pend = PEND_READ;
        c->pend_lba = c->next_lba++;
        service(c);
    }
}

static void falling(sdcard_t *c)
{
    if (c->out_pos >= c->out_len * 8u && (c->pend != PEND_NONE || c->read_multi))
    {
        if ((c->gap & 7u) == 0)
            service(c);
        c->gap = c->out_pos < c->out_len * 8u ? 0 : c->gap + 1;
    }
    if (c->out_pos < c->out_len * 8u)
    {
        unsigned i = c->out_pos++;

        c->miso = (c->out[i >> 3] >> (7u - (i & 7u))) & 1;
    }
    else
        c->miso = c->pend == PEND_WRITE ? 0 : 1;
}

void sdcard_abort(sdcard_t *c)
{
    c->in_state = IN_IDLE;
    c->pend = PEND_NONE;
    c->read_multi = 0;
    c->write_multi = 0;
    c->app = 0;
    c->wcount = 0;
    c->tok_bits = 0;
    out_reset(c);
    c->miso = 1;
}

void sdcard_reset(sdcard_t *c)
{
    sdcard_dev_t dev = c->dev;
    uint32_t io_count = c->io_count;

    memset(c, 0, sizeof *c);
    c->dev = dev;
    c->io_count = io_count;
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
