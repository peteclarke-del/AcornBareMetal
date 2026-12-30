#include "wd1770.h"
#include "acorn_debug.h"

#include <string.h>

/* Status bits. Bits 5, 2 and 1 mean different things after a Type I
 * command (spin-up, track 0, index) and after the others (record type,
 * lost data, DRQ). */
#define ST_MOTOR 0x80u
#define ST_PROTECT 0x40u
#define ST_SPUN 0x20u
#define ST_WRFAULT 0x20u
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

/* Index pulses only come while a disc turns in the selected drive, and not
 * while a changed disc is being swapped. */
static int spinning(const wd1770_t *f)
{
    return f->motor != 0 && f->unit >= 0 && f->drive[f->unit].data != NULL &&
           f->last_now >= f->ready_at[f->unit];
}

static uint64_t next_index(uint64_t now)
{
    return now - now % REV_TIME + REV_TIME;
}

/* The track under the head of the selected drive in the selected density
 * and side, loaded from the image when the head or side has changed since
 * the last call. NULL if there is none to read. */
static disc_track_t *track_for(wd1770_t *f)
{
    wd1770_drive_t *d;

    if (!spinning(f))
    {
        return NULL;
    }
    d = &f->drive[f->unit];
    if (d->img.enc != f->mfm || d->head >= d->tracks || f->side >= d->sides)
    {
        return NULL;
    }
    if (f->trk_valid == 0 || f->trk_unit != f->unit || f->trk_cyl != d->head ||
        f->trk_side != f->side)
    {
        f->trk_valid = 0;
        if (disc_image_load(&d->img, d->head, f->side, &f->trk) != 0)
        {
            return NULL;
        }
        disc_track_scan(&f->trk);
        f->trk_valid = 1;
        f->trk_unit = f->unit;
        f->trk_cyl = d->head;
        f->trk_side = f->side;
    }
    return &f->trk;
}

/* Whether a header answers the search the current phase is making. Only
 * Read Address takes a header with a bad CRC. */
static int header_wanted(const wd1770_t *f, const disc_idam_t *s)
{
    switch (f->phase)
    {
    case PH_ADDRESS:
        return 1;
    case PH_VERIFY:
        return s->c == f->track && s->id_crc_ok;
    default:
        return s->c == f->track && s->r == f->sector && s->id_crc_ok &&
               s->dam_pos != 0u;
    }
}

static uint64_t header_due(const disc_track_t *t, uint64_t now, uint32_t pos)
{
    uint64_t start = (uint64_t)pos * REV_TIME / t->len;
    uint64_t at = now % REV_TIME;

    return now + (start > at ? start - at : REV_TIME - at + start);
}

/* The wanted header that passes next, or -1 if the track has none. */
static int next_header(wd1770_t *f, uint64_t now, uint64_t *when)
{
    const disc_track_t *t = track_for(f);
    int best = -1;

    if (t == NULL)
    {
        return -1;
    }
    for (int i = 0; i < t->nsec; i++)
    {
        uint64_t at;

        if (!header_wanted(f, &t->sec[i]))
        {
            if (f->phase == PH_SEARCH && !t->sec[i].id_crc_ok &&
                t->sec[i].c == f->track && t->sec[i].r == f->sector)
            {
                f->crc_seen = 1;
            }
            continue;
        }
        at = header_due(t, now, t->sec[i].id_pos);
        if (best < 0 || at < *when)
        {
            best = i;
            *when = at;
        }
    }
    return best;
}

static void finish(wd1770_t *f, uint8_t bits, uint64_t now)
{
    f->status = (uint8_t)((f->status & ~ST_BUSY) | bits);
    DEVTRACE(DEVTRACE_FDC, DEVTRACE_DONE, bits, f->status);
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
    int slot = next_header(f, now, &when);

    f->sec_index = (unsigned)(slot < 0 ? 0 : slot);
    f->due = slot >= 0 && when < next_index(now) ? when : next_index(now);
}

static void begin_search(wd1770_t *f, int phase, uint64_t now)
{
    f->phase = phase;
    f->crc_seen = 0;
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

/* A header has passed under the head while searching. */
static void header_event(wd1770_t *f, uint64_t now)
{
    const disc_track_t *t = track_for(f);
    const disc_idam_t *h;
    unsigned bt = byte_time(f);

    /* The drive, side or density may have changed since the search was
     * scheduled; look again rather than read a header that isn't there. */
    if (t == NULL || f->sec_index >= (unsigned)t->nsec ||
        !header_wanted(f, &t->sec[f->sec_index]))
    {
        search(f, now);
        return;
    }
    h = &t->sec[f->sec_index];
    if (f->phase == PH_VERIFY)
    {
        finish(f, 0u, now);
        return;
    }
    if (f->phase == PH_ADDRESS)
    {
        memcpy(f->id, t->bytes + h->id_pos + 1u, sizeof(f->id));
        f->sector = f->id[0];
        f->end_bits = h->id_crc_ok ? 0u : ST_CRC;
        f->phase = PH_READ;
        f->byte_index = 0;
        f->byte_count = 6;
        f->due = now + bt;
        return;
    }
    f->byte_index = 0;
    f->pass++;
    f->byte_count = 128u << (h->n & 7u);
    f->end_bits = (uint8_t)((h->deleted ? ST_SPUN : 0u) |
                            (h->data_crc_ok ? 0u : ST_CRC));
    if (kind(f->command) == CMD_WRITE)
    {
        f->end_bits = 0u;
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
    if ((f->command & 0x10u) != 0u && kind(f->command) != CMD_ADDRESS &&
        f->end_bits == 0u)
    {
        f->sector++;
        begin_search(f, PH_SEARCH, now);
        return;
    }
    finish(f, f->end_bits, now);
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
    else
    {
        const disc_track_t *t = track_for(f);

        if (t != NULL && f->sec_index < (unsigned)t->nsec &&
            t->sec[f->sec_index].dam_pos != 0u)
        {
            const disc_idam_t *s = &t->sec[f->sec_index];

            f->data = f->byte_index < s->data_len
                          ? disc_track_byte(t, s->dam_pos + 1u + f->byte_index,
                                          f->pass)
                          : 0u;
        }
    }
    f->drq = 1;
    f->byte_index++;
    f->due = now + (f->byte_index == f->byte_count ? 2u : 1u) * byte_time(f);
}

/* Write the byte at the data position of the sector being written into the
 * loaded track. */
static void put_data(wd1770_t *f, uint8_t value)
{
    disc_track_t *t = track_for(f);

    if (t != NULL && f->sec_index < (unsigned)t->nsec)
    {
        const disc_idam_t *s = &t->sec[f->sec_index];

        if (s->dam_pos != 0u && f->byte_index < s->data_len)
        {
            t->bytes[s->dam_pos + 1u + f->byte_index] = value;
        }
    }
}

/* Store the written track. A track the image cannot hold and has no room to
 * reshape for is dropped from the cache and the command ends with a write
 * fault. */
static int keep_track(wd1770_t *f, wd1770_drive_t *d, const disc_track_t *t)
{
    int rc = disc_image_store(&d->img, d->head, f->side, t);

    if (rc == 0)
    {
        d->dirty = 1;
    }
    else if (rc == DISC_SHAPE)
    {
        f->trk_valid = 0;
    }
    return rc;
}

/* Keep the sector just written: reseal its CRC and store the track. */
static int commit_sector(wd1770_t *f)
{
    disc_track_t *t = track_for(f);
    wd1770_drive_t *d = selected(f);

    if (t == NULL || d == NULL)
    {
        return 0;
    }
    if (kind(f->command) == CMD_WRITE && f->sec_index < (unsigned)t->nsec &&
        t->sec[f->sec_index].dam_pos != 0u)
    {
        disc_idam_t *h = &t->sec[f->sec_index];

        h->deleted = (f->command & 0x01u) != 0u;
        t->bytes[h->dam_pos] = h->deleted ? DISC_DDAM : DISC_DAM;
    }
    disc_track_seal_data(t, (int)f->sec_index);
    d->img.writable = d->writable;
    return keep_track(f, d, t);
}

static void write_event(wd1770_t *f, uint64_t now)
{
    uint8_t value = f->data;

    if (f->byte_index == f->byte_count)
    {
        if (commit_sector(f) == DISC_SHAPE)
        {
            finish(f, ST_WRFAULT, now);
            return;
        }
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
    put_data(f, value);
    f->byte_index++;
    f->drq = f->byte_index < f->byte_count;
    f->due = now + (f->drq != 0 ? 1u : 2u) * byte_time(f);
}

/* Write one byte of the track being laid down. */
static void track_put(disc_track_t *t, uint32_t *pos, uint8_t value,
                      unsigned flags)
{
    if (*pos < t->len)
    {
        t->bytes[*pos] = value;
        t->flags[*pos] = (uint8_t)flags;
        (*pos)++;
    }
}

/* Write Track: the controller's stream interpreter. In MFM F5 and F6 write
 * A1 and C2 with a missing clock and F7 writes the CRC; in FM F8 to FE write
 * a mark and F7 writes the CRC. Every other byte is written as sent. */
static void format_byte(wd1770_t *f, uint8_t value)
{
    disc_track_t *t = track_for(f);
    int was_f5 = f->fmt_f5;

    f->fmt_f5 = 0;
    if (t == NULL)
    {
        return;
    }
    if (value == 0xF7u)
    {
        track_put(t, &f->fmt_pos, (uint8_t)(f->fmt_crc >> 8), 0u);
        track_put(t, &f->fmt_pos, (uint8_t)f->fmt_crc, 0u);
        return;
    }
    if (f->mfm != 0 && value == 0xF5u)
    {
        f->fmt_crc = disc_crc_step(was_f5 ? f->fmt_crc : 0xFFFFu, 0xA1u);
        f->fmt_f5 = 1;
        track_put(t, &f->fmt_pos, 0xA1u, DT_MARK);
        return;
    }
    if (f->mfm != 0 && value == 0xF6u)
    {
        track_put(t, &f->fmt_pos, 0xC2u, DT_MARK);
        return;
    }
    if (f->mfm == 0 && value >= 0xF8u && value <= 0xFEu)
    {
        f->fmt_crc = disc_crc_step(0xFFFFu, value);
        track_put(t, &f->fmt_pos, value, DT_MARK);
        return;
    }
    f->fmt_crc = disc_crc_step(f->fmt_crc, value);
    track_put(t, &f->fmt_pos, value, 0u);
}

/* The stream is over: find the sectors in what was written and store it. */
static int commit_track(wd1770_t *f)
{
    disc_track_t *t = track_for(f);
    wd1770_drive_t *d = selected(f);

    if (t == NULL || d == NULL)
    {
        return 0;
    }
    disc_track_scan(t);
    d->img.writable = d->writable;
    return keep_track(f, d, t);
}

static void track_event(wd1770_t *f, uint64_t now)
{
    uint8_t value = f->data;

    if (f->byte_index == f->byte_count)
    {
        if (f->phase == PH_WRITE_TRACK)
        {
            f->drq = 0;
            if (commit_track(f) == DISC_SHAPE)
            {
                finish(f, ST_WRFAULT, now);
                return;
            }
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
        {
            const disc_track_t *t = track_for(f);

            f->data = t != NULL && f->byte_index < t->len
                          ? disc_track_byte(t, f->byte_index, f->pass)
                          : (f->mfm != 0 ? 0x4Eu : 0xFFu);
        }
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
        f->fmt_pos = 0;
        f->fmt_f5 = 0;
        f->fmt_crc = 0xFFFFu;
        if (track_for(f) != NULL)
        {
            disc_track_clear(&f->trk, f->mfm);
        }
    }
    else
    {
        f->phase = PH_READ_TRACK;
    }
    f->byte_index = 0;
    f->pass++;
    f->byte_count = REV_TIME / byte_time(f);
    if (track_for(f) != NULL)
    {
        f->byte_count = f->trk.len;
    }
    track_event(f, now);
}

void wd1770_run(wd1770_t *f, uint64_t now)
{
    f->last_now = now;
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
                    finish(f, (uint8_t)(ST_RNF | (f->crc_seen ? ST_CRC : 0u)),
                           at);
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
        if (f->phase == PH_WRITE && f->byte_index != 0u)
        {
            commit_sector(f);
        }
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
        DEVTRACE(DEVTRACE_FDC, DEVTRACE_CMD, value, f->track);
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

void wd1770_reset(wd1770_t *f)
{
    wd1770_drive_t drives[WD1770_DRIVES];
    int unit = f->unit;
    int side = f->side;
    int mfm = f->mfm;
    uint32_t io_count[WD1770_DRIVES];
    uint8_t *spare[WD1770_DRIVES];
    size_t spare_cap[WD1770_DRIVES];
    int (*convert)(disc_image_t *img) = f->convert;
    uint64_t last_now = f->last_now;
    uint64_t ready_at[WD1770_DRIVES];

    memcpy(ready_at, f->ready_at, sizeof(ready_at));
    memcpy(spare, f->spare, sizeof(spare));
    memcpy(spare_cap, f->spare_cap, sizeof(spare_cap));
    memcpy(drives, f->drive, sizeof(drives));
    memcpy(io_count, f->io_count, sizeof(io_count));
    memset(f, 0, sizeof(*f));
    memcpy(f->drive, drives, sizeof(drives));
    memcpy(f->io_count, io_count, sizeof(io_count));
    memcpy(f->spare, spare, sizeof(spare));
    memcpy(f->spare_cap, spare_cap, sizeof(spare_cap));
    f->convert = convert;
    f->last_now = last_now;
    memcpy(f->ready_at, ready_at, sizeof(ready_at));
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

/* The disc in a drive has gone or been replaced: the track read from the old
 * one is dropped, a command using it ends without writing anything to the
 * new disc, and the drive turns no disc until the swap is done. A machine
 * that has not run yet starts ready. */
static void media_changed(wd1770_t *f, int drive)
{
    if (f->trk_valid != 0 && f->trk_unit == drive)
    {
        f->trk_valid = 0;
    }
    if ((f->status & ST_BUSY) != 0u && f->unit == drive)
    {
        f->drq = 0;
        finish(f, (f->command & 0x80u) != 0u ? ST_RNF : 0u, f->last_now);
    }
    f->ready_at[drive] = f->last_now != 0u ? f->last_now + DISC_CHANGE_TIME : 0u;
    DEVTRACE(DEVTRACE_FDC, DEVTRACE_CHANGE, drive, f->drive[drive].data != NULL);
}

void wd1770_clock_reset(wd1770_t *f)
{
    f->last_now = 0u;
    memset(f->ready_at, 0, sizeof(f->ready_at));
}

int wd1770_insert_image(wd1770_t *f, int drive, const disc_image_t *img,
                        int writable)
{
    wd1770_drive_t *d;

    if (drive < 0 || drive >= WD1770_DRIVES || img == NULL ||
        img->data == NULL || (img->sides != 1 && img->sides != 2))
    {
        return -1;
    }
    d = &f->drive[drive];
    d->img = *img;
    if (d->img.convert == NULL)
    {
        d->img.convert = f->convert;
        d->img.spare = f->spare[drive];
        d->img.spare_cap = f->spare_cap[drive];
    }
    d->data = img->data;
    d->size = img->size;
    d->sides = img->sides;
    d->tracks = img->tracks;
    d->sectors = img->sectors;
    d->mfm = img->enc == DISC_MFM;
    d->writable = writable != 0 && img->writable != 0;
    d->dirty = 0;
    media_changed(f, drive);
    return 0;
}

int wd1770_insert(wd1770_t *f, int drive, uint8_t *data, size_t size,
                  int sides, int sectors, int mfm, int writable)
{
    disc_image_t img;
    size_t per_track;

    if ((sides != 1 && sides != 2) || sectors < 1 || sectors > 18 ||
        data == NULL)
    {
        return -1;
    }
    per_track = (size_t)sides * (size_t)sectors * WD1770_SECTOR_SIZE;
    disc_image_sector_init(&img, data, size, mfm != 0 ? DISC_MFM : DISC_FM,
                           sides, (int)((size + per_track - 1u) / per_track),
                           sectors, (int)WD1770_SECTOR_SIZE);
    return wd1770_insert_image(f, drive, &img, writable);
}

void wd1770_eject(wd1770_t *f, int drive)
{
    if (drive >= 0 && drive < WD1770_DRIVES)
    {
        int head = f->drive[drive].head;

        memset(&f->drive[drive], 0, sizeof(f->drive[drive]));
        f->drive[drive].head = head;
        media_changed(f, drive);
    }
}

int wd1770_insert_layout(wd1770_t *fdc, int drive, uint8_t *data, size_t size,
                         int sides, int adfs, int writable)
{
    return adfs != 0
               ? wd1770_insert(fdc, drive, data, size, sides, 16, 1, writable)
               : wd1770_insert(fdc, drive, data, size, sides, 10, 0, writable);
}

void wd1770_set_spare(wd1770_t *fdc, int drive, uint8_t *buf, size_t cap,
                      int (*convert)(disc_image_t *img))
{
    if (drive >= 0 && drive < WD1770_DRIVES)
    {
        fdc->spare[drive] = buf;
        fdc->spare_cap[drive] = cap;
        fdc->convert = convert;
    }
}

int wd1770_take_dirty(wd1770_t *fdc, int drive)
{
    int dirty;

    if (drive < 0 || drive >= WD1770_DRIVES)
    {
        return 0;
    }
    dirty = fdc->drive[drive].dirty != 0
                ? 1 + (fdc->drive[drive].img.converted != 0)
                : 0;
    fdc->drive[drive].dirty = 0;
    return dirty;
}
