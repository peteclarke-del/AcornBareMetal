#include "i8271.h"
#include "acorn_debug.h"

#include <string.h>

/* Status register bits. */
#define ST_BUSY 0x80u
#define ST_RESULT 0x10u
#define ST_INT I8271_ST_INT
#define ST_DATA 0x04u

/* Result codes. */
#define RES_OK 0x00u
#define RES_CRC 0x0Eu
#define RES_DELETED 0x20u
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

/* Bytes of sync ahead of an FM address mark. */
#define SYNC_LEAD 6u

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

/* A drive is ready with a disc in it, once the change window has passed. */
static int drive_ready(const i8271_t *fdc, int unit)
{
    return fdc->drive[unit].data != NULL && fdc->last_now >= fdc->ready_at[unit];
}

static uint8_t input_port(const i8271_t *fdc, int unit)
{
    const i8271_drive_t *d = &fdc->drive[unit];
    uint8_t v = 0x80u;

    if (drive_ready(fdc, 0) && fdc->changed[0] == 0u)
    {
        v |= 0x04u;
    }
    if (drive_ready(fdc, 1) && fdc->changed[1] == 0u)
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
    DEVTRACE(DEVTRACE_FDC, DEVTRACE_DONE, code, fdc->status);
    fdc->phase = PH_IDLE;
    fdc->due = I8271_IDLE;
}

/* The track under the head of the selected drive and side, loaded from the
 * image when the head or side has changed since the last call. NULL if the
 * image has no such track. */
static disc_track_t *track_for(i8271_t *fdc)
{
    i8271_drive_t *d = &fdc->drive[fdc->unit];

    if (d->data == NULL || d->head >= d->tracks || fdc->side >= d->sides)
    {
        return NULL;
    }
    if (fdc->trk_valid == 0 || fdc->trk_unit != fdc->unit ||
        fdc->trk_cyl != d->head || fdc->trk_side != fdc->side)
    {
        fdc->trk_valid = 0;
        if (disc_image_load(&d->img, d->head, fdc->side, &fdc->trk) != 0)
        {
            return NULL;
        }
        disc_track_scan(&fdc->trk);
        fdc->trk_valid = 1;
        fdc->trk_unit = fdc->unit;
        fdc->trk_cyl = d->head;
        fdc->trk_side = fdc->side;
    }
    return &fdc->trk;
}

/* The header of the wanted sector on the track, or -1. */
static int find_header(i8271_t *fdc, int sector)
{
    const disc_track_t *t = track_for(fdc);

    for (int i = 0; t != NULL && i < t->nsec; i++)
    {
        const disc_idam_t *s = &t->sec[i];

        if (s->id_crc_ok && s->c == fdc->track && s->r == sector)
        {
            return i;
        }
    }
    return -1;
}

/* The data field of the sector being served, or NULL. */
static const disc_idam_t *served(i8271_t *fdc, disc_track_t **t)
{
    *t = track_for(fdc);
    if (*t == NULL || fdc->sec_index >= (unsigned)(*t)->nsec ||
        (*t)->sec[fdc->sec_index].dam_pos == 0u)
    {
        return NULL;
    }
    return &(*t)->sec[fdc->sec_index];
}

/* Time at which a header's sync next passes under the head. */
static uint64_t header_due(const disc_track_t *t, uint64_t now, uint32_t mark)
{
    uint64_t start = (uint64_t)(mark - SYNC_LEAD) * REV_TIME / t->len;
    uint64_t pos = now % REV_TIME;

    return now + (start >= pos ? start - pos : REV_TIME - pos + start);
}

/* Read ID starts at the first header after the index pulse; -1 if the
 * track has none. */
static int first_header(i8271_t *fdc)
{
    const disc_track_t *t = track_for(fdc);

    return t != NULL && t->nsec > 0 ? 0 : -1;
}

/* The next index pulse. */
static uint64_t index_due(uint64_t now)
{
    uint64_t pos = now % REV_TIME;

    return pos == 0u ? now : now + REV_TIME - pos;
}

/* Store the written track. A track the image cannot hold and has no room to
 * reshape for is dropped from the cache and the command fails as on a
 * protected disc. */
static int keep_track(i8271_t *fdc, i8271_drive_t *d, const disc_track_t *t)
{
    int rc = disc_image_store(&d->img, d->head, fdc->side, t);

    if (rc == 0)
    {
        d->dirty = 1;
        return 0;
    }
    if (rc == DISC_SHAPE)
    {
        fdc->trk_valid = 0;
        fdc->sec_result = RES_PROTECTED;
    }
    return rc;
}

/* Keep the sector just written: reseal its CRC and store the track. */
static int commit_sector(i8271_t *fdc)
{
    i8271_drive_t *d = &fdc->drive[fdc->unit];
    disc_track_t *t = track_for(fdc);

    if (t == NULL)
    {
        return 0;
    }
    if (fdc->sec_index < (unsigned)t->nsec && t->sec[fdc->sec_index].dam_pos != 0u)
    {
        disc_idam_t *h = &t->sec[fdc->sec_index];

        /* Write deleted data (0x0E, 0x0F) lays the deleted mark. */
        h->deleted = (fdc->command & 0x3Eu) == 0x0Eu;
        t->bytes[h->dam_pos] = h->deleted ? DISC_DDAM : DISC_DAM;
    }
    disc_track_seal_data(t, (int)fdc->sec_index);
    d->img.writable = d->writable;
    return keep_track(fdc, d, t);
}

static void begin_sector(i8271_t *fdc, uint64_t now)
{
    int op = current_op(fdc);
    int slot;

    if (op == OP_READ_ID)
    {
        slot = first_header(fdc);
    }
    else if (op == OP_FORMAT)
    {
        fdc->phase = PH_SECTOR;
        fdc->due = index_due(now);
        return;
    }
    else
    {
        slot = find_header(fdc, fdc->sector);
    }
    if (slot < 0)
    {
        fdc->phase = PH_END;
        fdc->result = RES_NOT_FOUND;
        fdc->due = now + 2u * REV_TIME;
        return;
    }
    fdc->sec_index = (unsigned)slot;
    fdc->sec_result = RES_OK;
    if (op == OP_READ || op == OP_VERIFY || op == OP_WRITE)
    {
        const disc_idam_t *s = &fdc->trk.sec[slot];

        /* The command's length is not the field's: the chip reads that many
         * bytes and finds the CRC where it does not belong. */
        if (fdc->sector_bytes != (128u << (s->n & 7u)))
        {
            fdc->sec_result = RES_CRC;
        }
        else if (op != OP_WRITE)
        {
            fdc->sec_result = !s->data_crc_ok ? RES_CRC
                              : s->deleted    ? RES_DELETED
                                              : RES_OK;
        }
    }
    fdc->phase = PH_SECTOR;
    fdc->due = header_due(&fdc->trk, now, fdc->trk.sec[slot].id_pos);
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
    fdc->sec_result = RES_OK;
    fdc->special[SR_OUTPUT] =
        (uint8_t)((fdc->special[SR_OUTPUT] & 0x3Fu) | (select << 6));
    fdc->unit = select == 2u ? 1 : 0;
    fdc->side = (fdc->special[SR_OUTPUT] >> 5) & 1;
    d = &fdc->drive[fdc->unit];
    if (select == 0u || select == 3u || (!drive_ready(fdc, fdc->unit) && op != OP_SEEK))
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
        fdc->format_n = 0;
    }
    else if (op == OP_READ_ID)
    {
        fdc->sectors_left = fdc->params[2];
        fdc->sector = 0;
        fdc->sector_bytes = 4u;
    }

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

    DEVTRACE(DEVTRACE_FDC, DEVTRACE_CMD, fdc->command, fdc->params[0]);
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
        for (int u = 0; u < I8271_DRIVES; u++)
        {
            if (drive_ready(fdc, u))
            {
                fdc->changed[u] = 0u;
            }
        }
        fdc->status = ST_RESULT;
        fdc->phase = PH_IDLE;
        return;
    default:
        break;
    }
    if (op_for(cmd) == OP_NONE)
    {
        fdc->unhandled++;
        fdc->unhandled_cmd = cmd;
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
    if (fdc->sectors_left <= 0 || fdc->sec_result != RES_OK)
    {
        fdc->phase = PH_END;
        fdc->result = fdc->sec_result;
        fdc->due = now + 2u * BYTE_TIME;
        return;
    }
    if (op == OP_READ_ID)
    {
        const disc_track_t *t = track_for(fdc);

        fdc->sec_index = (fdc->sec_index + 1u) %
                         (t != NULL && t->nsec > 0 ? (unsigned)t->nsec : 1u);
        fdc->due = t != NULL
                       ? header_due(t, now, t->sec[fdc->sec_index].id_pos)
                       : now + SLOT_TIME;
        return;
    }
    if (op == OP_FORMAT)
    {
        fdc->due = now + SLOT_TIME - 4u * BYTE_TIME;
        return;
    }
    begin_sector(fdc, now);
}

/* Lay the track out from the ID fields the CPU supplied: gap 1 after the
 * index, then each sector with its data field filled with 0xE5. A track the
 * image cannot hold (see disc_image_store) stays as the track under the head
 * until the head moves. */
static void format_track(i8271_t *fdc)
{
    i8271_drive_t *d = &fdc->drive[fdc->unit];
    disc_track_t *t = track_for(fdc);
    uint8_t fill[1024];
    unsigned gap1 = fdc->params[4] < 40u ? fdc->params[4] : 40u;

    if (t == NULL)
    {
        return;
    }
    memset(fill, 0xE5, sizeof fill);
    disc_track_clear(t, DISC_FM);
    t->cursor = gap1;
    for (unsigned i = 0; i < fdc->format_n; i++)
    {
        const uint8_t *id = fdc->format_ids[i];
        size_t size = (size_t)128 << (id[3] & 3u);

        if (disc_track_add_sector(t, id[0], id[1], id[2], (uint8_t)(id[3] & 3u),
                                  DISC_DAM, fill, size, 0u) != 0)
        {
            break;
        }
    }
    disc_track_scan(t);
    d->img.writable = d->writable;
    (void)keep_track(fdc, d, t);
}

/* An ID field has arrived; the last one completes the track. */
static void format_sector(i8271_t *fdc)
{
    if (fdc->format_n < DISC_MAX_SECTORS)
    {
        fdc->format_n++;
    }
    if (fdc->sectors_left <= 1)
    {
        format_track(fdc);
    }
}

/* One byte time of a read, write, read ID or format. */
static void data_step(i8271_t *fdc, uint64_t now)
{
    int op = current_op(fdc);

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
            else
            {
                commit_sector(fdc);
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
        const disc_track_t *t = track_for(fdc);

        if (t != NULL && fdc->sec_index < (unsigned)t->nsec)
        {
            const disc_idam_t *h = &t->sec[fdc->sec_index];

            fdc->data = disc_track_byte(t, h->id_pos + 1u + fdc->byte_index,
                                      fdc->pass);
            fdc->sec_result = h->id_crc_ok ? RES_OK : RES_CRC;
        }
    }
    else
    {
        disc_track_t *t;
        const disc_idam_t *sec = served(fdc, &t);

        fdc->data = sec != NULL && sec->dam_pos + 1u + fdc->byte_index < t->len
                        ? disc_track_byte(t, sec->dam_pos + 1u + fdc->byte_index,
                                          fdc->pass)
                        : 0u;
    }
    fdc->byte_index++;
    fdc->status = ST_BUSY | ST_INT | ST_DATA;
    fdc->due = now + BYTE_TIME;
}

void i8271_run(i8271_t *fdc, uint64_t now)
{
    fdc->last_now = now;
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
            fdc->pass++;
            if (current_op(fdc) == OP_VERIFY)
            {
                next_sector(fdc, at + (uint64_t)fdc->sector_bytes * BYTE_TIME);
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

            if (op == OP_WRITE)
            {
                disc_track_t *t;
                const disc_idam_t *sec = served(fdc, &t);

                if (sec != NULL && fdc->byte_index < sec->data_len)
                {
                    t->bytes[sec->dam_pos + 1u + fdc->byte_index] = value;
                }
            }
            else if (op == OP_FORMAT)
            {
                fdc->format_ids[fdc->format_n % DISC_MAX_SECTORS]
                               [fdc->byte_index & 3u] = value;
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

void i8271_reset(i8271_t *fdc)
{
    i8271_drive_t drives[I8271_DRIVES];
    uint32_t io_count[I8271_DRIVES];
    uint8_t *spare[I8271_DRIVES];
    size_t spare_cap[I8271_DRIVES];
    int (*convert)(disc_image_t *img) = fdc->convert;
    uint64_t last_now = fdc->last_now;
    uint64_t ready_at[I8271_DRIVES];
    uint8_t changed[I8271_DRIVES];
    uint32_t unhandled = fdc->unhandled;
    uint8_t unhandled_cmd = fdc->unhandled_cmd;

    memcpy(ready_at, fdc->ready_at, sizeof(ready_at));
    memcpy(changed, fdc->changed, sizeof(changed));
    memcpy(spare, fdc->spare, sizeof(spare));
    memcpy(spare_cap, fdc->spare_cap, sizeof(spare_cap));
    memcpy(drives, fdc->drive, sizeof(drives));
    memcpy(io_count, fdc->io_count, sizeof(io_count));
    memset(fdc, 0, sizeof(*fdc));
    memcpy(fdc->drive, drives, sizeof(drives));
    memcpy(fdc->io_count, io_count, sizeof(io_count));
    memcpy(fdc->spare, spare, sizeof(spare));
    memcpy(fdc->spare_cap, spare_cap, sizeof(spare_cap));
    fdc->convert = convert;
    fdc->last_now = last_now;
    memcpy(fdc->ready_at, ready_at, sizeof(ready_at));
    memcpy(fdc->changed, changed, sizeof(changed));
    fdc->unhandled = unhandled;
    fdc->unhandled_cmd = unhandled_cmd;
    fdc->due = I8271_IDLE;
    fdc->step_rate = 12u;
    fdc->settle = 10u;
}

void i8271_clock_reset(i8271_t *fdc)
{
    fdc->last_now = 0u;
    memset(fdc->ready_at, 0, sizeof(fdc->ready_at));
    memset(fdc->changed, 0, sizeof(fdc->changed));
}

void i8271_init(i8271_t *fdc)
{
    memset(fdc, 0, sizeof(*fdc));
    i8271_reset(fdc);
}

/* The disc in a drive has gone or been replaced: nothing read from the old
 * one may be served, and the drive is not ready until a new disc has been
 * swapped in and spun up. A machine that has not run yet starts ready. */
static void media_changed(i8271_t *fdc, int drive)
{
    if (fdc->trk_valid != 0 && fdc->trk_unit == drive)
    {
        fdc->trk_valid = 0;
    }
    if (fdc->phase != PH_IDLE && fdc->unit == drive && fdc->phase != PH_PARAMS)
    {
        finish(fdc, RES_NOT_READY);
    }
    fdc->ready_at[drive] = fdc->last_now != 0u ? fdc->last_now + DISC_CHANGE_TIME : 0u;
    fdc->changed[drive] = fdc->last_now != 0u;
    DEVTRACE(DEVTRACE_FDC, DEVTRACE_CHANGE, drive, fdc->drive[drive].data != NULL);
}

int i8271_insert_image(i8271_t *fdc, int drive, const disc_image_t *img,
                       int writable)
{
    i8271_drive_t *d;

    if (drive < 0 || drive >= I8271_DRIVES || img == NULL ||
        img->data == NULL || (img->sides != 1 && img->sides != 2) ||
        img->enc != DISC_FM)
    {
        return -1;
    }
    d = &fdc->drive[drive];
    d->img = *img;
    if (d->img.convert == NULL && drive >= 0)
    {
        d->img.convert = fdc->convert;
        d->img.spare = fdc->spare[drive];
        d->img.spare_cap = fdc->spare_cap[drive];
    }
    d->data = img->data;
    d->size = img->size;
    d->sides = img->sides;
    d->tracks = img->tracks;
    d->writable = writable != 0 && img->writable != 0;
    d->dirty = 0;
    media_changed(fdc, drive);
    return 0;
}

int i8271_insert(i8271_t *fdc, int drive, uint8_t *data, size_t size,
                 int sides, int writable)
{
    disc_image_t img;
    size_t per_track;

    if ((sides != 1 && sides != 2) || data == NULL)
    {
        return -1;
    }
    per_track = (size_t)sides * I8271_TRACK_SIZE;
    disc_image_sector_init(&img, data, size, DISC_FM, sides,
                           (int)((size + per_track - 1u) / per_track),
                           I8271_SECTORS, (int)I8271_SECTOR_SIZE);
    return i8271_insert_image(fdc, drive, &img, writable);
}

void i8271_set_spare(i8271_t *fdc, int drive, uint8_t *buf, size_t cap,
                     int (*convert)(disc_image_t *img))
{
    if (drive >= 0 && drive < I8271_DRIVES)
    {
        fdc->spare[drive] = buf;
        fdc->spare_cap[drive] = cap;
        fdc->convert = convert;
    }
}

int i8271_take_dirty(i8271_t *fdc, int drive)
{
    i8271_drive_t *d;
    int dirty;

    if (drive < 0 || drive >= I8271_DRIVES)
    {
        return 0;
    }
    d = &fdc->drive[drive];
    dirty = d->dirty != 0 ? 1 + (d->img.converted != 0) : 0;
    d->dirty = 0;
    return dirty;
}

void i8271_eject(i8271_t *fdc, int drive)
{
    if (drive >= 0 && drive < I8271_DRIVES)
    {
        int head = fdc->drive[drive].head;

        memset(&fdc->drive[drive], 0, sizeof(fdc->drive[drive]));
        fdc->drive[drive].head = head;
        media_changed(fdc, drive);
    }
}
