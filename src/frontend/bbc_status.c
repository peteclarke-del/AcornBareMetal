#include "bbc_status.h"

#include "format.h"

#include <string.h>

void bbc_status_init(bbc_status_t *s)
{
    memset(s, 0, sizeof *s);
}

/* A count that moved lights the drive and restarts its hold; otherwise the
 * light is on while the hold lasts. Any change of count counts, so a reset
 * that restarts it from zero shows too. */
static uint8_t light(uint32_t count, uint32_t *last, uint64_t *at,
                     uint8_t *dir, uint8_t write, uint64_t now, int started)
{
    if (started != 0 && count != *last)
    {
        *at = now;
        *dir = write != 0 ? BBC_STATUS_WRITE : BBC_STATUS_READ;
    }
    *last = count;
    if (*dir != BBC_STATUS_IDLE && *at != 0u && now - *at < BBC_STATUS_HOLD_US)
    {
        return *dir;
    }
    *dir = BBC_STATUS_IDLE;
    return BBC_STATUS_IDLE;
}

uint8_t bbc_status_stick(const joy_stick_t *stick)
{
    uint8_t bits = 0;

    bits |= stick->y < -16384 ? BBC_STATUS_JOY_UP : 0u;
    bits |= stick->y > 16384 ? BBC_STATUS_JOY_DOWN : 0u;
    bits |= stick->x < -16384 ? BBC_STATUS_JOY_LEFT : 0u;
    bits |= stick->x > 16384 ? BBC_STATUS_JOY_RIGHT : 0u;
    bits |= (stick->buttons & (JOY_FIRE1 | JOY_FIRE2)) != 0u
                ? BBC_STATUS_JOY_FIRE
                : 0u;
    return bits;
}

int bbc_status_warp(unsigned speed_pct)
{
    return speed_pct > 105u;
}

int bbc_status_update(bbc_status_t *s, const acorn_status_t *m,
                      const bbc_status_live_t *live, uint64_t now_us)
{
    bbc_status_view_t v;
    int lit = 0;
    int changed;

    /* An activity time of 0 means none yet, so keep the clock off 0. */
    now_us += 1u;
    memset(&v, 0, sizeof v);
    v.has = m->has;
    v.live = *live;
    v.caps = m->caps != 0;
    v.shift = m->shift != 0;
    v.tape_motor = m->tape_motor != 0;
    v.tape_pos_x10 = m->tape_pos_x10;
    for (int d = 0; d < ACORN_STATUS_DRIVES; d++)
    {
        v.drive[d].motor = m->drive[d].motor != 0;
        v.drive[d].track = m->drive[d].track;
        v.drive[d].side = m->drive[d].side != 0;
        v.drive[d].loaded = m->drive[d].loaded != 0;
        v.drive[d].rw = light(m->drive[d].io_count, &s->drive_count[d],
                              &s->drive_at[d], &s->drive_dir[d],
                              m->drive[d].io_write, now_us, s->started);
        lit |= v.drive[d].rw != BBC_STATUS_IDLE;
    }
    v.mmc = light(m->mmc_io_count, &s->mmc_count, &s->mmc_at, &s->mmc_dir,
                  m->mmc_write, now_us, s->started);
    lit |= v.mmc != BBC_STATUS_IDLE;
    lit |= v.tape_motor != 0;
    if (lit != 0)
    {
        s->busy_at = now_us;
        s->busy_seen = 1;
    }
    s->started = 1;
    changed = memcmp(&v, &s->view, sizeof v) != 0;
    s->view = v;
    return changed;
}

int bbc_status_busy(const bbc_status_t *s, uint64_t now_us, uint64_t linger_us)
{
    return s->busy_seen != 0 && now_us + 1u - s->busy_at <= linger_us;
}

void bbc_status_rate_reset(bbc_status_rate_t *r)
{
    memset(r, 0, sizeof *r);
}

int bbc_status_rate_field(bbc_status_rate_t *r, uint64_t now_us, int ran,
                          int shown, int late)
{
    uint16_t speed;
    uint16_t fps;
    uint8_t was_late;
    int changed;

    if (r->started == 0)
    {
        r->started = 1;
        r->start_us = now_us;
        return 0;
    }
    r->ran += ran > 0 ? (unsigned)ran : 0u;
    r->shown += shown != 0;
    r->late |= late != 0;
    if (now_us - r->start_us < BBC_STATUS_RATE_WINDOW_US)
    {
        return 0;
    }
    speed = (uint16_t)(r->ran * 100u / BBC_STATUS_FIELDS_PER_SECOND);
    fps = (uint16_t)(r->shown * 10u);
    was_late = r->late != 0;
    changed = speed != r->speed_pct || fps != r->fps_x10 ||
              was_late != r->late_last;
    r->speed_pct = speed;
    r->fps_x10 = fps;
    r->late_last = was_late;
    r->start_us = now_us;
    r->ran = 0;
    r->shown = 0;
    r->late = 0;
    return changed;
}

/* Row building ------------------------------------------------------------*/

typedef struct
{
    bbc_status_cells_t *cells;
    unsigned col;
} row_t;

static void put(row_t *r, const char *text, uint8_t attr)
{
    for (; *text != '\0' && r->col < BBC_STATUS_COLS; text++, r->col++)
    {
        r->cells->ch[r->col] = *text;
        r->cells->attr[r->col] = attr;
    }
}

/* One space between items, none at the start of the row. */
static void gap(row_t *r)
{
    if (r->col != 0u)
    {
        put(r, " ", BBC_STATUS_ATTR_TEXT);
    }
}

static uint8_t rw_attr(uint8_t rw, uint8_t motor)
{
    if (rw == BBC_STATUS_WRITE)
    {
        return BBC_STATUS_ATTR_WRITE;
    }
    if (rw == BBC_STATUS_READ)
    {
        return BBC_STATUS_ATTR_READ;
    }
    return motor != 0 ? BBC_STATUS_ATTR_ON : BBC_STATUS_ATTR_DIM;
}

static char rw_char(uint8_t rw)
{
    return rw == BBC_STATUS_WRITE ? 'W' : rw == BBC_STATUS_READ ? 'R' : ' ';
}

static void led(row_t *r, const char *name, int lit)
{
    gap(r);
    put(r, name, lit != 0 ? BBC_STATUS_ATTR_ON : BBC_STATUS_ATTR_DIM);
}

/* Right-hand items in priority order, most important first: speed, throttle,
 * debugger hold, viewer, control client, mute. At most "keep" are
 * put, in that order on screen. */
#define RIGHT_ITEMS 6u

static void build_right(const bbc_status_view_t *v, row_t *right,
                        unsigned keep)
{
    char text[24];

    if (keep >= 1u && v->live.speed_pct != 0u)
    {
        gap(right);
        bbc_snprintf(text, sizeof text, "%u%% %u.%u",
                     (unsigned)v->live.speed_pct,
                     (unsigned)(v->live.fps_x10 / 10u),
                     (unsigned)(v->live.fps_x10 % 10u));
        put(right, text,
            v->live.late != 0 ? BBC_STATUS_ATTR_WARN : BBC_STATUS_ATTR_TEXT);
    }
    if (keep >= 2u && v->live.throttled != 0)
    {
        gap(right);
        put(right, "THR", BBC_STATUS_ATTR_WARN);
    }
    if (keep >= 6u && v->live.muted != 0)
    {
        gap(right);
        put(right, "MUTE", BBC_STATUS_ATTR_DIM);
    }
    if (keep >= 4u && v->live.viewer != 0)
    {
        gap(right);
        put(right, "VNC", BBC_STATUS_ATTR_ON);
    }
    if (keep >= 5u && v->live.control != 0)
    {
        gap(right);
        put(right, "CTL", BBC_STATUS_ATTR_ON);
    }
    if (keep >= 3u && v->live.debugger != 0)
    {
        gap(right);
        put(right, "DBG", BBC_STATUS_ATTR_WARN);
    }
}

void bbc_status_cells(const bbc_status_view_t *v, bbc_status_cells_t *cells)
{
    row_t r = {cells, 0};
    row_t right = {cells, 0};
    char text[24];
    bbc_status_cells_t rcells;
    unsigned rlen;

    memset(cells->ch, ' ', sizeof cells->ch);
    memset(cells->attr, BBC_STATUS_ATTR_TEXT, sizeof cells->attr);

    led(&r, "PWR", v->live.power);
    if ((v->has & ACORN_STATUS_HAS_CAPS) != 0u)
    {
        led(&r, "CAPS", v->caps);
    }
    if ((v->has & ACORN_STATUS_HAS_SHIFT) != 0u)
    {
        led(&r, "SHFT", v->shift);
    }
    for (int d = 0; d < ACORN_STATUS_DRIVES; d++)
    {
        if ((v->has & (ACORN_STATUS_HAS_DRIVE0 << d)) == 0u)
        {
            continue;
        }
        gap(&r);
        if (v->drive[d].loaded != 0)
        {
            bbc_snprintf(text, sizeof text, "D%d T%02u %c", d,
                     (unsigned)v->drive[d].track, rw_char(v->drive[d].rw));
            put(&r, text, rw_attr(v->drive[d].rw, v->drive[d].motor));
        }
        else
        {
            bbc_snprintf(text, sizeof text, "D%d --   ", d);
            put(&r, text, BBC_STATUS_ATTR_DIM);
        }
    }
    if ((v->has & ACORN_STATUS_HAS_TAPE) != 0u)
    {
        gap(&r);
        if (v->tape_pos_x10 != ACORN_STATUS_TAPE_NONE)
        {
            bbc_snprintf(text, sizeof text, "TAPE %u%%",
                     (unsigned)(v->tape_pos_x10 / 10u));
        }
        else
        {
            bbc_snprintf(text, sizeof text, "TAPE --");
        }
        put(&r, text,
            v->tape_motor != 0 ? BBC_STATUS_ATTR_ON : BBC_STATUS_ATTR_DIM);
    }
    if ((v->has & ACORN_STATUS_HAS_MMC) != 0u)
    {
        gap(&r);
        bbc_snprintf(text, sizeof text, "SD %c", rw_char(v->mmc));
        put(&r, text, rw_attr(v->mmc, 0));
    }

    /* The right-hand group is built apart, then set against the edge. When
     * the two do not fit together, the least useful right-hand items go
     * first and the speed stays longest. */
    for (unsigned drop = 0; drop <= RIGHT_ITEMS; drop++)
    {
        memset(&rcells, 0, sizeof rcells);
        right.cells = &rcells;
        right.col = 0;
        build_right(v, &right, RIGHT_ITEMS - drop);
        rlen = right.col;
        if (rlen == 0u)
        {
            break;
        }
        if (r.col + 1u + rlen <= BBC_STATUS_COLS)
        {
            memcpy(&cells->ch[BBC_STATUS_COLS - rlen], rcells.ch, rlen);
            memcpy(&cells->attr[BBC_STATUS_COLS - rlen], rcells.attr, rlen);
            break;
        }
    }
}

int bbc_status_cells_equal(const bbc_status_cells_t *a,
                           const bbc_status_cells_t *b)
{
    return memcmp(a, b, sizeof *a) == 0;
}
