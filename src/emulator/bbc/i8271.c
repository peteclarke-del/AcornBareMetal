#include "i8271.h"

#include <string.h>

/* Status register bits. */
#define ST_BUSY 0x80u
#define ST_RESULT 0x10u
#define ST_INT 0x08u
#define ST_DATA 0x04u

/* Result codes. */
#define RES_OK 0x00u
#define RES_CRC 0x0Eu
#define RES_NOT_READY 0x10u
#define RES_PROTECTED 0x12u
#define RES_NOT_FOUND 0x18u

/* Special registers. */
#define SR_TRACK0 0x12u
#define SR_MODE 0x17u
#define SR_TRACK1 0x1Au
#define SR_INPUT 0x22u
#define SR_OUTPUT 0x23u

/* 2 MHz cycles: one FM byte, one turn of a 300 rpm disc, one millisecond. */
#define BYTE_TIME 128u
#define REV_TIME 400000u
#define MS_TIME 2000u
#define SLOT_TIME (REV_TIME / I8271_SECTORS)

#define MAX_TRACK 83

enum
{
    PH_IDLE = 0,
    PH_PARAMS,
    PH_SEEK,
    PH_SECTOR,
    PH_DATA,
    PH_END
};

enum
{
    OP_NONE = 0,
    OP_READ,
    OP_WRITE,
    OP_VERIFY,
    OP_READ_ID,
    OP_FORMAT,
    OP_SEEK
};

static int params_for(uint8_t cmd)
{
    switch (cmd)
    {
    case 0x00u:
    case 0x04u:
    case 0x23u:
        return 5;
    case 0x0Bu:
    case 0x0Fu:
    case 0x13u:
    case 0x17u:
    case 0x1Bu:
    case 0x1Fu:
        return 3;
    case 0x0Au:
    case 0x0Eu:
    case 0x12u:
    case 0x16u:
    case 0x1Eu:
    case 0x3Au:
        return 2;
    case 0x29u:
    case 0x3Du:
        return 1;
    case 0x35u:
        return 4;
    default:
        return 0;
    }
}

static int op_for(uint8_t cmd)
{
    switch (cmd)
    {
    case 0x0Au:
    case 0x0Bu:
    case 0x0Eu:
    case 0x0Fu:
        return OP_WRITE;
    case 0x12u:
    case 0x13u:
    case 0x16u:
    case 0x17u:
        return OP_READ;
    case 0x1Bu:
        return OP_READ_ID;
    case 0x1Eu:
    case 0x1Fu:
        return OP_VERIFY;
    case 0x23u:
        return OP_FORMAT;
    case 0x29u:
        return OP_SEEK;
    default:
        return OP_NONE;
    }
}

static int current_op(const i8271_t *fdc)
{
    return op_for((uint8_t)(fdc->command & 0x3Fu));
}

static uint8_t input_port(const i8271_t *fdc, int unit)
{
    const i8271_drive_t *d = &fdc->drive[unit];
    uint8_t v = 0x80u;

    if (fdc->drive[0].data != NULL)
    {
        v |= 0x04u;
    }
    if (fdc->drive[1].data != NULL)
    {
        v |= 0x40u;
    }
    if (d->data != NULL && d->writable == 0)
    {
        v |= 0x08u;
    }
    if (d->head == 0)
    {
        v |= 0x02u;
    }
    return v;
}

static void finish(i8271_t *fdc, uint8_t code)
{
    fdc->result = code;
    fdc->status = ST_RESULT | ST_INT;
    fdc->phase = PH_IDLE;
    fdc->due = I8271_IDLE;
}

/* Byte offset of the current sector, or -1 if the head is over a track the
 * image doesn't have or the sector number isn't on the track. */
static long sector_offset(const i8271_t *fdc, int sector)
{
    const i8271_drive_t *d = &fdc->drive[fdc->unit];

    if (d->head >= d->tracks || fdc->side >= d->sides || sector < 0 ||
        sector >= I8271_SECTORS)
    {
        return -1;
    }
    return ((long)d->head * d->sides + fdc->side) * (long)I8271_TRACK_SIZE +
           (long)sector * (long)I8271_SECTOR_SIZE;
}

static uint8_t image_get(const i8271_drive_t *d, long offset)
{
    return offset >= 0 && (size_t)offset < d->size ? d->data[offset] : 0u;
}

static void image_put(i8271_drive_t *d, long offset, uint8_t value)
{
    if (offset >= 0 && (size_t)offset < d->size)
    {
        d->data[offset] = value;
        d->dirty = 1;
    }
}

/* Time at which sector 'sector' next passes under the head. */
static uint64_t sector_due(uint64_t now, int sector)
{
    uint64_t start = (uint64_t)sector * SLOT_TIME;
    uint64_t pos = now % REV_TIME;

    return now + (start >= pos ? start - pos : REV_TIME - pos + start);
}

static void begin_sector(i8271_t *fdc, uint64_t now)
{
    int op = current_op(fdc);

    if (op == OP_READ_ID && sector_offset(fdc, 0) < 0)
    {
        fdc->phase = PH_END;
        fdc->result = RES_NOT_FOUND;
        fdc->due = now + 2u * REV_TIME;
        return;
    }
    if (op == OP_READ_ID || op == OP_FORMAT)
    {
        fdc->phase = PH_SECTOR;
        fdc->due = op == OP_FORMAT ? sector_due(now, 0) : now + SLOT_TIME / 8u;
        return;
    }
    if (fdc->track != fdc->drive[fdc->unit].head ||
        sector_offset(fdc, fdc->sector) < 0)
    {
        fdc->phase = PH_END;
        fdc->result = RES_NOT_FOUND;
        fdc->due = now + 2u * REV_TIME;
        return;
    }
    fdc->phase = PH_SECTOR;
    fdc->due = sector_due(now, fdc->sector);
}

static void start_disc_command(i8271_t *fdc, uint64_t now)
{
    uint8_t cmd = (uint8_t)(fdc->command & 0x3Fu);
    int op = op_for(cmd);
    unsigned select = (unsigned)(fdc->command >> 6) & 3u;
    i8271_drive_t *d;
    uint8_t *track_reg;
    int target = fdc->params[0];
    int steps;
    uint64_t delay;

    fdc->commands++;
    fdc->special[SR_OUTPUT] =
        (uint8_t)((fdc->special[SR_OUTPUT] & 0x3Fu) | (select << 6));
    fdc->unit = select == 2u ? 1 : 0;
    fdc->side = (fdc->special[SR_OUTPUT] >> 5) & 1;
    d = &fdc->drive[fdc->unit];
    if (select == 0u || select == 3u || (d->data == NULL && op != OP_SEEK))
    {
        fdc->status = ST_BUSY;
        fdc->phase = PH_END;
        fdc->result = RES_NOT_READY;
        fdc->due = now + MS_TIME;
        return;
    }

    track_reg = &fdc->special[fdc->unit == 0 ? SR_TRACK0 : SR_TRACK1];
    if (target == 0)
    {
        steps = d->head;
        d->head = 0;
    }
    else
    {
        int head = d->head + (target - (int)*track_reg);
        steps = head > d->head ? head - d->head : d->head - head;
        d->head = head < 0 ? 0 : (head > MAX_TRACK ? MAX_TRACK : head);
    }
    *track_reg = (uint8_t)target;

    fdc->track = target;
    fdc->sector = fdc->params[1];
    if (cmd & 0x01u)
    {
        fdc->sectors_left = fdc->params[2] & 0x1F;
        fdc->sector_bytes = 128u << ((fdc->params[2] >> 5) & 7u);
    }
    else
    {
        fdc->sectors_left = 1;
        fdc->sector_bytes = 128u;
    }
    if (op == OP_FORMAT)
    {
        fdc->sectors_left = fdc->params[2] & 0x1F;
        fdc->sector_bytes = 4u;
    }
    else if (op == OP_READ_ID)
    {
        fdc->sectors_left = fdc->params[2];
        fdc->sector = 0;
        fdc->sector_bytes = 4u;
    }
    fdc->size_mismatch =
        (op == OP_READ || op == OP_WRITE || op == OP_VERIFY) &&
        fdc->sector_bytes != I8271_SECTOR_SIZE;

    delay = (uint64_t)steps * (fdc->step_rate != 0u ? fdc->step_rate : 1u) *
            MS_TIME;
    if (steps != 0)
    {
        delay += (uint64_t)fdc->settle * 2u * MS_TIME;
    }
    fdc->status = ST_BUSY;
    fdc->phase = PH_SEEK;
    fdc->due = now + delay + MS_TIME;
}

static void execute(i8271_t *fdc, uint64_t now)
{
    uint8_t cmd = (uint8_t)(fdc->command & 0x3Fu);
    unsigned select = (unsigned)(fdc->command >> 6) & 3u;

    switch (cmd)
    {
    case 0x35u:
        if (fdc->params[0] == 0x0Du)
        {
            fdc->step_rate = fdc->params[1];
            fdc->settle = fdc->params[2];
        }
        fdc->status = 0;
        fdc->phase = PH_IDLE;
        return;
    case 0x3Au:
        fdc->special[fdc->params[0] & 0x3Fu] = fdc->params[1];
        fdc->status = 0;
        fdc->phase = PH_IDLE;
        return;
    case 0x3Du:
        fdc->result = (fdc->params[0] & 0x3Fu) == SR_INPUT
                          ? input_port(fdc, select == 2u ? 1 : 0)
                          : fdc->special[fdc->params[0] & 0x3Fu];
        fdc->status = ST_RESULT;
        fdc->phase = PH_IDLE;
        return;
    case 0x2Cu:
        fdc->result = input_port(fdc, select == 2u ? 1 : 0);
        fdc->status = ST_RESULT;
        fdc->phase = PH_IDLE;
        return;
    default:
        break;
    }
    if (op_for(cmd) == OP_NONE)
    {
        fdc->status = ST_BUSY;
        fdc->phase = PH_END;
        fdc->result = RES_NOT_FOUND;
        fdc->due = now + MS_TIME;
        return;
    }
    start_disc_command(fdc, now);
}

static void next_sector(i8271_t *fdc, uint64_t now)
{
    int op = current_op(fdc);

    fdc->sectors_left--;
    fdc->sector++;
    fdc->byte_index = 0;
    if (fdc->sectors_left <= 0)
    {
        fdc->phase = PH_END;
        fdc->result = fdc->size_mismatch ? RES_CRC : RES_OK;
        fdc->due = now + 2u * BYTE_TIME;
        return;
    }
    if (op == OP_READ_ID || op == OP_FORMAT)
    {
        fdc->due = now + (op == OP_FORMAT ? SLOT_TIME - 4u * BYTE_TIME
                                          : SLOT_TIME);
        if (op == OP_READ_ID)
        {
            fdc->sector %= I8271_SECTORS;
        }
        return;
    }
    begin_sector(fdc, now);
}

static void format_sector(i8271_t *fdc)
{
    i8271_drive_t *d = &fdc->drive[fdc->unit];
    long offset = sector_offset(fdc, fdc->format_id[2]);
    unsigned i;

    if (offset < 0)
    {
        return;
    }
    for (i = 0; i < I8271_SECTOR_SIZE; i++)
    {
        image_put(d, offset + (long)i, 0xE5u);
    }
}

/* One byte time of a read, write, read ID or format. */
static void data_step(i8271_t *fdc, uint64_t now)
{
    int op = current_op(fdc);
    i8271_drive_t *d = &fdc->drive[fdc->unit];

    if ((fdc->status & ST_DATA) != 0u)
    {
        /* The CPU hasn't taken the last byte yet; wait for it. */
        fdc->due = now + BYTE_TIME;
        return;
    }
    if (op == OP_WRITE || op == OP_FORMAT)
    {
        if (fdc->byte_index == fdc->sector_bytes)
        {
            if (op == OP_FORMAT)
            {
                format_sector(fdc);
            }
            next_sector(fdc, now);
            return;
        }
        fdc->status = ST_BUSY | ST_INT | ST_DATA;
        fdc->due = now + BYTE_TIME;
        return;
    }
    if (fdc->byte_index == fdc->sector_bytes)
    {
        next_sector(fdc, now);
        return;
    }
    if (op == OP_READ_ID)
    {
        static const uint8_t size_code = 1u;
        uint8_t id[4];

        id[0] = (uint8_t)d->head;
        id[1] = 0u;
        id[2] = (uint8_t)fdc->sector;
        id[3] = size_code;
        fdc->data = id[fdc->byte_index];
    }
    else
    {
        long offset = sector_offset(fdc, fdc->sector);
        fdc->data = fdc->byte_index < I8271_SECTOR_SIZE
                        ? image_get(d, offset + (long)fdc->byte_index)
                        : 0u;
    }
    fdc->byte_index++;
    fdc->status = ST_BUSY | ST_INT | ST_DATA;
    fdc->due = now + BYTE_TIME;
}

void i8271_run(i8271_t *fdc, uint64_t now)
{
    while (fdc->due <= now)
    {
        uint64_t at = fdc->due;

        switch (fdc->phase)
        {
        case PH_SEEK:
            if (current_op(fdc) == OP_SEEK)
            {
                finish(fdc, RES_OK);
                break;
            }
            if ((current_op(fdc) == OP_WRITE || current_op(fdc) == OP_FORMAT) &&
                fdc->drive[fdc->unit].writable == 0)
            {
                finish(fdc, RES_PROTECTED);
                break;
            }
            begin_sector(fdc, at);
            break;
        case PH_SECTOR:
            fdc->byte_index = 0;
            if (current_op(fdc) == OP_VERIFY)
            {
                next_sector(fdc, at + (uint64_t)I8271_SECTOR_SIZE * BYTE_TIME);
                break;
            }
            fdc->phase = PH_DATA;
            data_step(fdc, at);
            break;
        case PH_DATA:
            data_step(fdc, at);
            break;
        case PH_END:
            if ((fdc->status & ST_DATA) != 0u)
            {
                fdc->due = at + BYTE_TIME;
                break;
            }
            finish(fdc, fdc->result);
            break;
        default:
            fdc->due = I8271_IDLE;
            break;
        }
    }
}

uint8_t i8271_read(i8271_t *fdc, unsigned reg, uint64_t now)
{
    i8271_run(fdc, now);
    switch (reg & 7u)
    {
    case 0:
        return fdc->status;
    case 1:
        fdc->status &= (uint8_t)~(ST_RESULT | ST_INT);
        return fdc->result;
    case 4:
    case 5:
    case 6:
    case 7:
        if ((fdc->status & ST_DATA) != 0u)
        {
            fdc->io_count[fdc->unit & 1]++;
            fdc->io_write[fdc->unit & 1] = 0;
        }
        fdc->status &= (uint8_t)~(ST_INT | ST_DATA);
        return fdc->data;
    default:
        return 0u;
    }
}

uint8_t i8271_peek(const i8271_t *fdc, unsigned reg)
{
    switch (reg & 7u)
    {
    case 0:
        return fdc->status;
    case 1:
        return fdc->result;
    case 4:
    case 5:
    case 6:
    case 7:
        return fdc->data;
    default:
        return 0u;
    }
}

void i8271_write(i8271_t *fdc, unsigned reg, uint8_t value, uint64_t now)
{
    i8271_run(fdc, now);
    switch (reg & 7u)
    {
    case 0:
        fdc->command = value;
        fdc->param_count = 0;
        fdc->params_needed = params_for((uint8_t)(value & 0x3Fu));
        fdc->status = ST_BUSY;
        fdc->due = I8271_IDLE;
        if (fdc->params_needed == 0)
        {
            execute(fdc, now);
        }
        else
        {
            fdc->phase = PH_PARAMS;
        }
        return;
    case 1:
        if (fdc->phase == PH_PARAMS && fdc->param_count < fdc->params_needed)
        {
            fdc->params[fdc->param_count++] = value;
            if (fdc->param_count == fdc->params_needed)
            {
                execute(fdc, now);
            }
        }
        return;
    case 2:
        if ((value & 1u) != 0u)
        {
            i8271_reset(fdc);
        }
        return;
    case 4:
    case 5:
    case 6:
    case 7:
        if ((fdc->status & ST_DATA) != 0u && fdc->phase == PH_DATA)
        {
            int op = current_op(fdc);

            if (op == OP_WRITE && fdc->byte_index < I8271_SECTOR_SIZE)
            {
                image_put(&fdc->drive[fdc->unit],
                          sector_offset(fdc, fdc->sector) +
                              (long)fdc->byte_index,
                          value);
            }
            else if (op == OP_FORMAT)
            {
                fdc->format_id[fdc->byte_index & 3u] = value;
            }
            fdc->byte_index++;
        }
        if ((fdc->status & ST_DATA) != 0u)
        {
            fdc->io_count[fdc->unit & 1]++;
            fdc->io_write[fdc->unit & 1] = 1;
        }
        fdc->data = value;
        fdc->status &= (uint8_t)~(ST_INT | ST_DATA);
        return;
    default:
        return;
    }
}

int i8271_irq(const i8271_t *fdc)
{
    return (fdc->status & ST_INT) != 0u;
}

void i8271_reset(i8271_t *fdc)
{
    i8271_drive_t drives[I8271_DRIVES];
    uint32_t io_count[I8271_DRIVES];

    memcpy(drives, fdc->drive, sizeof(drives));
    memcpy(io_count, fdc->io_count, sizeof(io_count));
    memset(fdc, 0, sizeof(*fdc));
    memcpy(fdc->drive, drives, sizeof(drives));
    memcpy(fdc->io_count, io_count, sizeof(io_count));
    fdc->due = I8271_IDLE;
    fdc->step_rate = 12u;
    fdc->settle = 10u;
}

void i8271_init(i8271_t *fdc)
{
    memset(fdc, 0, sizeof(*fdc));
    i8271_reset(fdc);
}

int i8271_insert(i8271_t *fdc, int drive, uint8_t *data, size_t size,
                 int sides, int writable)
{
    i8271_drive_t *d;
    size_t per_track;

    if (drive < 0 || drive >= I8271_DRIVES || (sides != 1 && sides != 2) ||
        data == NULL)
    {
        return -1;
    }
    d = &fdc->drive[drive];
    per_track = (size_t)sides * I8271_TRACK_SIZE;
    d->data = data;
    d->size = size;
    d->sides = sides;
    d->tracks = (int)((size + per_track - 1u) / per_track);
    d->writable = writable != 0;
    d->dirty = 0;
    return 0;
}

void i8271_eject(i8271_t *fdc, int drive)
{
    if (drive >= 0 && drive < I8271_DRIVES)
    {
        int head = fdc->drive[drive].head;

        memset(&fdc->drive[drive], 0, sizeof(fdc->drive[drive]));
        fdc->drive[drive].head = head;
    }
}
