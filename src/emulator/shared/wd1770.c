#include "wd1770.h"

#include <string.h>

/* Status bits. Bits 5, 2 and 1 mean different things after a Type I
 * command (spin-up, track 0, index) and after the others (record type,
 * lost data, DRQ). */
#define ST_MOTOR 0x80u
#define ST_PROTECT 0x40u
#define ST_SPUN 0x20u
#define ST_RNF 0x10u
#define ST_CRC 0x08u
#define ST_TRACK0 0x04u
#define ST_LOST 0x04u
#define ST_INDEX 0x02u
#define ST_DRQ 0x02u
#define ST_BUSY 0x01u

/* 2 MHz cycles: one turn of a 300 rpm disc, one millisecond. */
#define REV_TIME 400000u
#define MS_TIME 2000u
#define INDEX_TIME (4u * MS_TIME)
#define SETTLE_TIME (30u * MS_TIME)
#define HEADER_GAP 16u
#define DATA_GAP 30u

#define MAX_TRACK 83
#define SEARCH_PULSES 5
#define SPINUP_PULSES 6
#define MOTOR_PULSES 9

static const uint32_t k_step_ms[4] = {6u, 12u, 20u, 30u};

enum
{
    PH_IDLE = 0,
    PH_SPINUP,
    PH_STEP,
    PH_SETTLE,
    PH_VERIFY,
    PH_SEARCH,
    PH_ADDRESS,
    PH_READ,
    PH_WRITE,
    PH_TRACK_WAIT,
    PH_READ_TRACK,
    PH_WRITE_TRACK,
    PH_INDEX_IRQ
};

enum
{
    CMD_RESTORE = 0,
    CMD_SEEK,
    CMD_STEP,
    CMD_STEP_IN,
    CMD_STEP_OUT,
    CMD_READ,
    CMD_WRITE,
    CMD_ADDRESS,
    CMD_READ_TRACK,
    CMD_WRITE_TRACK
};

static int kind(uint8_t cmd)
{
    switch (cmd >> 4)
    {
    case 0x0u:
        return CMD_RESTORE;
    case 0x1u:
        return CMD_SEEK;
    case 0x2u:
    case 0x3u:
        return CMD_STEP;
    case 0x4u:
    case 0x5u:
        return CMD_STEP_IN;
    case 0x6u:
    case 0x7u:
        return CMD_STEP_OUT;
    case 0x8u:
    case 0x9u:
        return CMD_READ;
    case 0xAu:
    case 0xBu:
        return CMD_WRITE;
    case 0xCu:
        return CMD_ADDRESS;
    case 0xEu:
        return CMD_READ_TRACK;
    default:
        return CMD_WRITE_TRACK;
    }
}

static unsigned byte_time(const wd1770_t *f)
{
    return f->mfm != 0 ? 64u : 128u;
}

static wd1770_drive_t *selected(wd1770_t *f)
{
    return f->unit >= 0 ? &f->drive[f->unit] : NULL;
}

/* Index pulses only come while a disc turns in the selected drive. */
static int spinning(const wd1770_t *f)
{
    return f->motor != 0 && f->unit >= 0 && f->drive[f->unit].data != NULL;
}

static uint64_t next_index(uint64_t now)
{
    return now - now % REV_TIME + REV_TIME;
}

/* Non-zero if the head is over a track of the image that can be read in
 * the selected density and side. */
static int track_ok(const wd1770_t *f)
{
    const wd1770_drive_t *d;

    if (!spinning(f))
    {
        return 0;
    }
    d = &f->drive[f->unit];
    return d->mfm == f->mfm && d->head < d->tracks && f->side < d->sides;
}

static long sector_offset(const wd1770_t *f, int sector)
{
    const wd1770_drive_t *d = &f->drive[f->unit];

    return (((long)d->head * d->sides + f->side) * d->sectors + sector) *
           (long)WD1770_SECTOR_SIZE;
}

static uint8_t image_get(const wd1770_drive_t *d, long offset)
{
    return offset >= 0 && (size_t)offset < d->size ? d->data[offset] : 0u;
}

static void image_put(wd1770_drive_t *d, long offset, uint8_t value)
{
    if (offset >= 0 && (size_t)offset < d->size)
    {
        d->data[offset] = value;
        d->dirty = 1;
    }
}

static uint64_t header_due(const wd1770_t *f, uint64_t now, int slot,
                           int sectors)
{
    uint64_t start = (uint64_t)slot * (REV_TIME / (uint64_t)sectors) +
                     HEADER_GAP * byte_time(f);
    uint64_t pos = now % REV_TIME;

    return now + (start > pos ? start - pos : REV_TIME - pos + start);
}

/* The sector whose header passes next, or -1 if the wanted one isn't on
 * this track. 'wanted' of -1 takes any header. */
static int next_slot(const wd1770_t *f, uint64_t now, int wanted,
                     uint64_t *when)
{
    int n;
    int best = -1;

    if (!track_ok(f))
    {
        return -1;
    }
    n = f->drive[f->unit].sectors;
    if (wanted >= n)
    {
        return -1;
    }
    for (int s = wanted >= 0 ? wanted : 0; s < (wanted >= 0 ? wanted + 1 : n);
         s++)
    {
        uint64_t t = header_due(f, now, s, n);

        if (best < 0 || t < *when)
        {
            best = s;
            *when = t;
        }
    }
    return best;
}

static void finish(wd1770_t *f, uint8_t bits, uint64_t now)
{
    f->status = (uint8_t)((f->status & ~ST_BUSY) | bits);
    f->intrq = 1;
    f->phase = PH_IDLE;
    f->due = WD1770_IDLE;
    f->motor_idle_at = now;
}

static void update_motor(wd1770_t *f, uint64_t now)
{
    if (f->motor != 0 && f->phase == PH_IDLE &&
        now >= f->motor_idle_at + (uint64_t)MOTOR_PULSES * REV_TIME)
    {
        f->motor = 0;
    }
}

/* Header-searching phases wake at each header that may match and at each
 * index pulse, and give up after SEARCH_PULSES pulses. */
static void search(wd1770_t *f, uint64_t now)
{
    uint64_t when = WD1770_IDLE;
    int head = f->unit >= 0 ? f->drive[f->unit].head : -1;
    int wanted = -1;
    int slot;

    /* ID fields carry the head's track; a track register that differs
     * matches nothing. */
    if (f->phase == PH_SEARCH)
    {
        wanted = f->track == head ? f->sector : 255;
    }
    else if (f->phase == PH_VERIFY && f->track != head)
    {
        wanted = 255;
    }
    slot = next_slot(f, now, wanted, &when);
    f->byte_index = (unsigned)(slot < 0 ? 0 : slot);
    f->due = slot >= 0 && when < next_index(now) ? when : next_index(now);
}

static void begin_search(wd1770_t *f, int phase, uint64_t now)
{
    f->phase = phase;
    f->steps_left = SEARCH_PULSES;
    search(f, now);
}

static void begin_data(wd1770_t *f, uint64_t now)
{
    uint8_t cmd = f->command;
    int k = kind(cmd);
    wd1770_drive_t *d = selected(f);

    if (k == CMD_WRITE || k == CMD_WRITE_TRACK)
    {
        if (d == NULL || d->data == NULL || d->writable == 0)
        {
            finish(f, ST_PROTECT, now);
            return;
        }
    }
    if ((cmd & 0x04u) != 0u && k >= CMD_READ)
    {
        f->phase = PH_SETTLE;
        f->due = now + SETTLE_TIME;
        return;
    }
    if (k == CMD_READ || k == CMD_WRITE)
    {
        begin_search(f, PH_SEARCH, now);
    }
    else if (k == CMD_ADDRESS)
    {
        begin_search(f, PH_ADDRESS, now);
    }
    else
    {
        f->drq = k == CMD_WRITE_TRACK;
        f->phase = PH_TRACK_WAIT;
        f->due = next_index(now);
    }
}

static void begin_action(wd1770_t *f, uint64_t now)
{
    uint8_t cmd = f->command;
    int k = kind(cmd);

    if (k >= CMD_READ)
    {
        begin_data(f, now);
        return;
    }
    if (k == CMD_RESTORE)
    {
        f->steps_left = 255;
        f->step_dir = -1;
    }
    else if (k == CMD_SEEK)
    {
        f->steps_left = 256;
    }
    else
    {
        if (k != CMD_STEP)
        {
            f->step_dir = k == CMD_STEP_IN ? 1 : -1;
        }
        f->steps_left = 1;
    }
    f->phase = PH_STEP;
    f->due = now;
}

static void step_head(wd1770_t *f)
{
    wd1770_drive_t *d = selected(f);
    int head;

    if (d == NULL)
    {
        return;
    }
    head = d->head + f->step_dir;
    d->head = head < 0 ? 0 : head > MAX_TRACK ? MAX_TRACK : head;
}

static void end_steps(wd1770_t *f, uint64_t now)
{
    if ((f->command & 0x04u) != 0u)
    {
        f->phase = PH_SETTLE;
        f->due = now + SETTLE_TIME;
        return;
    }
    finish(f, 0u, now);
}

static void step_event(wd1770_t *f, uint64_t now)
{
    int k = kind(f->command);
    uint64_t rate = (uint64_t)k_step_ms[f->command & 3u] * MS_TIME;
    wd1770_drive_t *d = selected(f);

    if (k == CMD_RESTORE)
    {
        if (d != NULL && d->head == 0)
        {
            f->track = 0;
            end_steps(f, now);
            return;
        }
        if (f->steps_left-- == 0)
        {
            finish(f, ST_RNF, now);
            return;
        }
        step_head(f);
        f->due = now + rate;
        return;
    }
    if (k == CMD_SEEK)
    {
        if (f->track == f->data)
        {
            end_steps(f, now);
            return;
        }
        f->step_dir = f->data > f->track ? 1 : -1;
        f->track = (uint8_t)(f->track + f->step_dir);
        step_head(f);
        f->due = now + rate;
        return;
    }
    if (f->steps_left == 0)
    {
        end_steps(f, now);
        return;
    }
    f->steps_left = 0;
    if ((f->command & 0x10u) != 0u)
    {
        f->track = (uint8_t)(f->track + f->step_dir);
    }
    step_head(f);
    f->due = now + rate;
}

static uint16_t crc_step(uint16_t crc, uint8_t value)
{
    crc ^= (uint16_t)(value << 8);
    for (int i = 0; i < 8; i++)
    {
        unsigned shifted = (unsigned)crc << 1;

        crc = (uint16_t)((crc & 0x8000u) != 0u ? shifted ^ 0x1021u : shifted);
    }
    return crc;
}

/* A header has passed under the head while searching. */
static void header_event(wd1770_t *f, uint64_t now)
{
    int slot = (int)f->byte_index;
    unsigned bt = byte_time(f);

    /* The drive, side or density may have changed since the search was
     * scheduled; look again rather than read a header that isn't there. */
    if (!track_ok(f) ||
        (f->phase != PH_ADDRESS && f->track != f->drive[f->unit].head))
    {
        search(f, now);
        return;
    }
    if (f->phase == PH_VERIFY)
    {
        finish(f, 0u, now);
        return;
    }
    if (f->phase == PH_ADDRESS)
    {
        uint16_t crc = 0xFFFFu;

        if (f->mfm != 0)
        {
            crc = crc_step(crc_step(crc_step(crc, 0xA1u), 0xA1u), 0xA1u);
        }
        f->id[0] = (uint8_t)f->drive[f->unit].head;
        f->id[1] = (uint8_t)f->side;
        f->id[2] = (uint8_t)slot;
        f->id[3] = 1u;
        crc = crc_step(crc, 0xFEu);
        for (int i = 0; i < 4; i++)
        {
            crc = crc_step(crc, f->id[i]);
        }
        f->id[4] = (uint8_t)(crc >> 8);
        f->id[5] = (uint8_t)crc;
        f->sector = f->id[0];
        f->phase = PH_READ;
        f->byte_index = 0;
        f->byte_count = 6;
        f->due = now + bt;
        return;
    }
    f->byte_index = 0;
    f->byte_count = WD1770_SECTOR_SIZE;
    if (kind(f->command) == CMD_WRITE)
    {
        f->phase = PH_WRITE;
        f->drq = 1;
        f->due = now + (f->mfm != 0 ? 22u : 11u) * bt;
        return;
    }
    f->phase = PH_READ;
    f->due = now + DATA_GAP * bt;
}

static void sector_done(wd1770_t *f, uint64_t now)
{
    if ((f->command & 0x10u) != 0u && kind(f->command) != CMD_ADDRESS)
    {
        f->sector++;
        begin_search(f, PH_SEARCH, now);
        return;
    }
    finish(f, 0u, now);
}

static void read_event(wd1770_t *f, uint64_t now)
{
    if (f->byte_index == f->byte_count)
    {
        sector_done(f, now);
        return;
    }
    if (f->drq != 0)
    {
        f->status |= ST_LOST;
    }
    if (kind(f->command) == CMD_ADDRESS)
    {
        f->data = f->id[f->byte_index];
    }
    else if (track_ok(f))
    {
        f->data = image_get(&f->drive[f->unit],
                            sector_offset(f, f->sector) +
                                (long)f->byte_index);
    }
    f->drq = 1;
    f->byte_index++;
    f->due = now + (f->byte_index == f->byte_count ? 2u : 1u) * byte_time(f);
}

static void write_event(wd1770_t *f, uint64_t now)
{
    uint8_t value = f->data;

    if (f->byte_index == f->byte_count)
    {
        sector_done(f, now);
        return;
    }
    if (f->drq != 0)
    {
        if (f->byte_index == 0)
        {
            f->drq = 0;
            finish(f, ST_LOST, now);
            return;
        }
        f->status |= ST_LOST;
        value = 0u;
    }
    if (track_ok(f))
    {
        image_put(&f->drive[f->unit],
                  sector_offset(f, f->sector) + (long)f->byte_index, value);
    }
    f->byte_index++;
    f->drq = f->byte_index < f->byte_count;
    f->due = now + (f->drq != 0 ? 1u : 2u) * byte_time(f);
}

/* Write Track: pick ID and data fields out of the raw stream and store
 * each data field in the image sector its ID names. */
static void format_byte(wd1770_t *f, uint8_t value)
{
    wd1770_drive_t *d = selected(f);

    if (f->fmt_state == 1)
    {
        f->fmt_id[f->fmt_count++] = value;
        if (f->fmt_count == 4u)
        {
            f->fmt_state = 0;
            f->fmt_have_id = 1;
        }
        return;
    }
    if (f->fmt_state == 2)
    {
        if (track_ok(f) && f->fmt_id[3] == 1u && f->fmt_id[2] < d->sectors)
        {
            image_put(d,
                      sector_offset(f, f->fmt_id[2]) + (long)f->fmt_count,
                      value);
        }
        if (++f->fmt_count == (128u << (f->fmt_id[3] & 3u)))
        {
            f->fmt_state = 0;
            f->fmt_have_id = 0;
        }
        return;
    }
    if (value == 0xFEu)
    {
        f->fmt_state = 1;
        f->fmt_count = 0;
    }
    else if ((value == 0xFBu || value == 0xF8u) && f->fmt_have_id != 0)
    {
        f->fmt_state = 2;
        f->fmt_count = 0;
    }
}

static void track_event(wd1770_t *f, uint64_t now)
{
    uint8_t value = f->data;

    if (f->byte_index == f->byte_count)
    {
        if (f->phase == PH_WRITE_TRACK)
        {
            f->drq = 0;
        }
        finish(f, 0u, now);
        return;
    }
    if (f->phase == PH_READ_TRACK)
    {
        if (f->drq != 0)
        {
            f->status |= ST_LOST;
        }
        f->data = f->mfm != 0 ? 0x4Eu : 0xFFu;
        f->drq = 1;
    }
    else
    {
        if (f->drq != 0)
        {
            f->status |= ST_LOST;
            value = 0u;
        }
        format_byte(f, value);
        f->drq = f->byte_index + 1u < f->byte_count;
    }
    f->byte_index++;
    f->due = now + byte_time(f);
}

static void index_wait_event(wd1770_t *f, uint64_t now)
{
    if (!spinning(f))
    {
        f->due = next_index(now);
        return;
    }
    if (kind(f->command) == CMD_WRITE_TRACK)
    {
        if (f->drq != 0)
        {
            f->drq = 0;
            finish(f, ST_LOST, now);
            return;
        }
        f->phase = PH_WRITE_TRACK;
        f->fmt_state = 0;
        f->fmt_have_id = 0;
    }
    else
    {
        f->phase = PH_READ_TRACK;
    }
    f->byte_index = 0;
    f->byte_count = REV_TIME / byte_time(f);
    track_event(f, now);
}

void wd1770_run(wd1770_t *f, uint64_t now)
{
    while (f->due <= now)
    {
        uint64_t at = f->due;

        switch (f->phase)
        {
        case PH_SPINUP:
            if (spinning(f) && --f->steps_left == 0)
            {
                if (f->type1_status != 0)
                {
                    f->status |= ST_SPUN;
                }
                begin_action(f, at);
                break;
            }
            f->due = next_index(at);
            break;
        case PH_STEP:
            step_event(f, at);
            break;
        case PH_SETTLE:
            if (kind(f->command) < CMD_READ)
            {
                begin_search(f, PH_VERIFY, at);
                break;
            }
            f->command &= (uint8_t)~0x04u;
            begin_data(f, at);
            break;
        case PH_VERIFY:
        case PH_SEARCH:
        case PH_ADDRESS:
            if (at % REV_TIME == 0u)
            {
                if (spinning(f) && --f->steps_left == 0)
                {
                    finish(f, ST_RNF, at);
                    break;
                }
                search(f, at);
                break;
            }
            header_event(f, at);
            break;
        case PH_READ:
            read_event(f, at);
            break;
        case PH_WRITE:
            write_event(f, at);
            break;
        case PH_TRACK_WAIT:
            index_wait_event(f, at);
            break;
        case PH_READ_TRACK:
        case PH_WRITE_TRACK:
            track_event(f, at);
            break;
        case PH_INDEX_IRQ:
            if (spinning(f))
            {
                f->intrq = 1;
                f->phase = PH_IDLE;
                f->due = WD1770_IDLE;
                break;
            }
            f->due = next_index(at);
            break;
        default:
            f->due = WD1770_IDLE;
            break;
        }
    }
}

static void force_interrupt(wd1770_t *f, uint8_t cmd, uint64_t now)
{
    if ((f->status & ST_BUSY) != 0u)
    {
        f->status &= (uint8_t)~ST_BUSY;
        f->motor_idle_at = now;
    }
    else
    {
        f->type1_status = 1;
    }
    f->drq = 0;
    f->phase = PH_IDLE;
    f->due = WD1770_IDLE;
    if ((cmd & 0x08u) != 0u)
    {
        f->intrq = 1;
    }
    else if ((cmd & 0x04u) != 0u)
    {
        f->phase = PH_INDEX_IRQ;
        f->due = next_index(now);
    }
}

static void start(wd1770_t *f, uint8_t cmd, uint64_t now)
{
    update_motor(f, now);
    f->intrq = 0;
    if ((cmd & 0xF0u) == 0xD0u)
    {
        force_interrupt(f, cmd, now);
        return;
    }
    if ((f->status & ST_BUSY) != 0u)
    {
        return;
    }
    f->command = cmd;
    f->commands++;
    f->drq = 0;
    f->type1_status = (cmd & 0x80u) == 0u;
    f->status = ST_BUSY;
    if (f->motor == 0)
    {
        f->motor = 1;
        if ((cmd & 0x08u) == 0u)
        {
            f->phase = PH_SPINUP;
            f->steps_left = SPINUP_PULSES;
            f->due = next_index(now);
            return;
        }
    }
    if (f->type1_status != 0)
    {
        f->status |= ST_SPUN;
    }
    begin_action(f, now);
}

uint8_t wd1770_read(wd1770_t *f, unsigned reg, uint64_t now)
{
    uint8_t v;

    wd1770_run(f, now);
    switch (reg & 3u)
    {
    case 0:
        update_motor(f, now);
        f->intrq = 0;
        v = f->status;
        if (f->motor != 0)
        {
            v |= ST_MOTOR;
        }
        if (f->type1_status != 0)
        {
            const wd1770_drive_t *d = selected(f);

            v &= (uint8_t)~(ST_PROTECT | ST_TRACK0 | ST_INDEX);
            if (d != NULL && d->data != NULL && d->writable == 0)
            {
                v |= ST_PROTECT;
            }
            if (d != NULL && d->head == 0)
            {
                v |= ST_TRACK0;
            }
            if (spinning(f) && now % REV_TIME < INDEX_TIME)
            {
                v |= ST_INDEX;
            }
        }
        else if (f->drq != 0)
        {
            v |= ST_DRQ;
        }
        return v;
    case 1:
        return f->track;
    case 2:
        return f->sector;
    default:
        if (f->unit >= 0 && f->unit < WD1770_DRIVES && f->drq != 0)
        {
            f->io_count[f->unit]++;
            f->io_write[f->unit] = 0;
        }
        f->drq = 0;
        return f->data;
    }
}

uint8_t wd1770_peek(const wd1770_t *f, unsigned reg)
{
    switch (reg & 3u)
    {
    case 0:
        return (uint8_t)(f->status | (f->motor != 0 ? ST_MOTOR : 0u));
    case 1:
        return f->track;
    case 2:
        return f->sector;
    default:
        return f->data;
    }
}

void wd1770_write(wd1770_t *f, unsigned reg, uint8_t value, uint64_t now)
{
    wd1770_run(f, now);
    switch (reg & 3u)
    {
    case 0:
        start(f, value, now);
        return;
    case 1:
        f->track = value;
        return;
    case 2:
        f->sector = value;
        return;
    default:
        if (f->unit >= 0 && f->unit < WD1770_DRIVES && f->drq != 0)
        {
            f->io_count[f->unit]++;
            f->io_write[f->unit] = 1;
        }
        f->data = value;
        f->drq = 0;
        return;
    }
}

void wd1770_select(wd1770_t *f, int unit, int side, int mfm, uint64_t now)
{
    wd1770_run(f, now);
    f->unit = unit >= 0 && unit < WD1770_DRIVES ? unit : -1;
    f->side = side != 0;
    f->mfm = mfm != 0;
}

int wd1770_nmi(const wd1770_t *f)
{
    return f->intrq != 0 || f->drq != 0;
}

void wd1770_reset(wd1770_t *f)
{
    wd1770_drive_t drives[WD1770_DRIVES];
    int unit = f->unit;
    int side = f->side;
    int mfm = f->mfm;
    uint32_t io_count[WD1770_DRIVES];

    memcpy(drives, f->drive, sizeof(drives));
    memcpy(io_count, f->io_count, sizeof(io_count));
    memset(f, 0, sizeof(*f));
    memcpy(f->drive, drives, sizeof(drives));
    memcpy(f->io_count, io_count, sizeof(io_count));
    f->unit = unit;
    f->side = side;
    f->mfm = mfm;
    f->sector = 1u;
    f->step_dir = -1;
    f->type1_status = 1;
    f->due = WD1770_IDLE;
}

void wd1770_init(wd1770_t *f)
{
    memset(f, 0, sizeof(*f));
    f->unit = -1;
    wd1770_reset(f);
}

int wd1770_insert(wd1770_t *f, int drive, uint8_t *data, size_t size,
                  int sides, int sectors, int mfm, int writable)
{
    wd1770_drive_t *d;
    size_t per_track;

    if (drive < 0 || drive >= WD1770_DRIVES || (sides != 1 && sides != 2) ||
        sectors < 1 || sectors > 18 || data == NULL)
    {
        return -1;
    }
    d = &f->drive[drive];
    per_track = (size_t)sides * (size_t)sectors * WD1770_SECTOR_SIZE;
    d->data = data;
    d->size = size;
    d->sides = sides;
    d->sectors = sectors;
    d->mfm = mfm != 0;
    d->tracks = (int)((size + per_track - 1u) / per_track);
    d->writable = writable != 0;
    d->dirty = 0;
    return 0;
}

void wd1770_eject(wd1770_t *f, int drive)
{
    if (drive >= 0 && drive < WD1770_DRIVES)
    {
        int head = f->drive[drive].head;

        memset(&f->drive[drive], 0, sizeof(f->drive[drive]));
        f->drive[drive].head = head;
    }
}

int wd1770_insert_layout(wd1770_t *fdc, int drive, uint8_t *data, size_t size,
                         int sides, int adfs, int writable)
{
    return adfs != 0
               ? wd1770_insert(fdc, drive, data, size, sides, 16, 1, writable)
               : wd1770_insert(fdc, drive, data, size, sides, 10, 0, writable);
}

int wd1770_take_dirty(wd1770_t *fdc, int drive)
{
    int dirty;

    if (drive < 0 || drive >= WD1770_DRIVES)
    {
        return 0;
    }
    dirty = fdc->drive[drive].dirty;
    fdc->drive[drive].dirty = 0;
    return dirty;
}
