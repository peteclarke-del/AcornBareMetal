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

/* Items --------------------------------------------------------------------*/

/* Candidates in screen order for each group, each with a rank: the highest
 * ranks are dropped last. */
typedef struct
{
    bbc_status_item_t item;
    uint8_t rank;
    uint8_t right;
    uint8_t kept;
} cand_t;

typedef struct
{
    cand_t c[BBC_STATUS_ITEMS];
    unsigned n;
} cands_t;

enum
{
    RANK_MUTE = 1,
    RANK_OC,
    RANK_CTL,
    RANK_VNC,
    RANK_TUBE,
    RANK_JOY2,
    RANK_JOY1,
    RANK_SD,
    RANK_TAPE,
    RANK_SHIFT,
    RANK_CAPS,
    RANK_DRIVE0, /* drives take four ranks, drive 0 the highest */
    RANK_WARP = RANK_DRIVE0 + ACORN_STATUS_DRIVES,
    RANK_THR,
    RANK_POWER,
    RANK_PAUSE,
    RANK_FPS,
    RANK_SPEED
};

static cand_t *add(cands_t *cs, uint8_t kind, uint8_t rank, int right,
                   const char *text)
{
    cand_t *c;
    size_t n = strlen(text);

    if (cs->n >= BBC_STATUS_ITEMS)
    {
        return NULL;
    }
    c = &cs->c[cs->n++];
    memset(c, 0, sizeof *c);
    c->rank = rank;
    c->right = right != 0;
    c->kept = 1;
    c->item.kind = kind;
    c->item.attr = BBC_STATUS_ATTR_TEXT;
    memcpy(c->item.text, text, n < BBC_ITEM_TEXT_MAX ? n : BBC_ITEM_TEXT_MAX - 1u);
    n = strlen(c->item.text);
    c->item.w = (uint16_t)(kind == BBC_ITEM_LED ? BBC_ITEM_LED_CELLS +
                                                      (n != 0u ? 1u + n : 0u)
                           : kind == BBC_ITEM_STICK
                               ? n + 1u + BBC_ITEM_STICK_CELLS
                               : n);
    return c;
}

static cand_t *add_led(cands_t *cs, uint8_t rank, int right, const char *text,
                       uint8_t led)
{
    cand_t *c = add(cs, BBC_ITEM_LED, rank, right, text);

    if (c != NULL)
    {
        c->item.led = led;
    }
    return c;
}

static uint8_t drive_led(uint8_t rw, uint8_t motor)
{
    return rw == BBC_STATUS_WRITE  ? BBC_LED_RED
           : rw == BBC_STATUS_READ ? BBC_LED_GREEN
           : motor != 0            ? BBC_LED_AMBER
                                   : BBC_LED_OFF;
}

static void build_items(const bbc_status_view_t *v, cands_t *cs)
{
    const bbc_status_live_t *l = &v->live;
    char text[BBC_ITEM_TEXT_MAX];
    cand_t *c;

    add_led(cs, RANK_POWER, 0, "PWR", l->power != 0 ? BBC_LED_GREEN : BBC_LED_OFF);
    if ((v->has & ACORN_STATUS_HAS_CAPS) != 0u)
    {
        add_led(cs, RANK_CAPS, 0, "CAPS", v->caps != 0 ? BBC_LED_RED : BBC_LED_OFF);
    }
    if ((v->has & ACORN_STATUS_HAS_SHIFT) != 0u)
    {
        add_led(cs, RANK_SHIFT, 0, "SHFT",
                v->shift != 0 ? BBC_LED_AMBER : BBC_LED_OFF);
    }
    for (int d = 0; d < ACORN_STATUS_DRIVES; d++)
    {
        if ((v->has & (ACORN_STATUS_HAS_DRIVE0 << d)) == 0u)
        {
            continue;
        }
        if (v->drive[d].loaded != 0)
        {
            bbc_snprintf(text, sizeof text, "D%d T%02u", d,
                         (unsigned)v->drive[d].track);
            add_led(cs, (uint8_t)(RANK_DRIVE0 + ACORN_STATUS_DRIVES - 1 - d),
                    0, text, drive_led(v->drive[d].rw, v->drive[d].motor));
        }
        else
        {
            bbc_snprintf(text, sizeof text, "D%d --", d);
            c = add_led(cs, (uint8_t)(RANK_DRIVE0 + ACORN_STATUS_DRIVES - 1 - d),
                        0, text, BBC_LED_OFF);
            if (c != NULL)
            {
                c->item.attr = BBC_STATUS_ATTR_DIM;
            }
        }
    }
    if ((v->has & ACORN_STATUS_HAS_TAPE) != 0u)
    {
        if (v->tape_pos_x10 != ACORN_STATUS_TAPE_NONE)
        {
            bbc_snprintf(text, sizeof text, "TAPE %u%%%s",
                         (unsigned)(v->tape_pos_x10 / 10u),
                         v->tape_motor != 0 ? " PLAY" : "");
        }
        else
        {
            bbc_snprintf(text, sizeof text, "TAPE --");
        }
        c = add_led(cs, RANK_TAPE, 0, text,
                    v->tape_motor != 0 ? BBC_LED_AMBER : BBC_LED_OFF);
        if (c != NULL && v->tape_motor == 0 &&
            v->tape_pos_x10 == ACORN_STATUS_TAPE_NONE)
        {
            c->item.attr = BBC_STATUS_ATTR_DIM;
        }
    }
    if ((v->has & ACORN_STATUS_HAS_MMC) != 0u)
    {
        add_led(cs, RANK_SD, 0, "SD", drive_led(v->mmc, 0));
    }
    if (l->tube != 0)
    {
        add_led(cs, RANK_TUBE, 0, "TUBE", BBC_LED_OFF);
    }
    if ((v->has & ACORN_STATUS_HAS_JOY) != 0u)
    {
        for (int p = 0; p < 2; p++)
        {
            bbc_snprintf(text, sizeof text, "J%d", p + 1);
            c = add(cs, BBC_ITEM_STICK, (uint8_t)(p == 0 ? RANK_JOY1 : RANK_JOY2),
                    0, text);
            if (c != NULL)
            {
                c->item.stick = l->stick[p];
            }
        }
    }

    if (l->viewer != 0)
    {
        add_led(cs, RANK_VNC, 1, "VNC", BBC_LED_GREEN);
    }
    if (l->control != 0)
    {
        add_led(cs, RANK_CTL, 1, "CTL", BBC_LED_GREEN);
    }
    if (l->muted != 0)
    {
        c = add(cs, BBC_ITEM_TEXT, RANK_MUTE, 1, "MUTE");
        if (c != NULL)
        {
            c->item.attr = BBC_STATUS_ATTR_DIM;
        }
    }
    if (l->overclock > 1u)
    {
        bbc_snprintf(text, sizeof text, "OC %ux", (unsigned)l->overclock);
        add(cs, BBC_ITEM_TEXT, RANK_OC, 1, text);
    }
    if (l->throttled != 0)
    {
        c = add(cs, BBC_ITEM_TEXT, RANK_THR, 1, "THR");
        if (c != NULL)
        {
            c->item.attr = BBC_STATUS_ATTR_WARN;
        }
    }
    if (l->warp != 0)
    {
        add(cs, BBC_ITEM_TEXT, RANK_WARP, 1, "WARP");
    }
    if (l->debugger != 0)
    {
        c = add(cs, BBC_ITEM_TEXT, RANK_PAUSE, 1, "PAUSE");
        if (c != NULL)
        {
            c->item.attr = BBC_STATUS_ATTR_WARN;
        }
    }
    if (l->speed_pct != 0u)
    {
        bbc_snprintf(text, sizeof text, "SPD %u%%", (unsigned)l->speed_pct);
        c = add(cs, BBC_ITEM_TEXT, RANK_SPEED, 1, text);
        if (c != NULL && l->late != 0)
        {
            c->item.attr = BBC_STATUS_ATTR_WARN;
        }
        bbc_snprintf(text, sizeof text, "%u.%u fps", (unsigned)(l->fps_x10 / 10u),
                     (unsigned)(l->fps_x10 % 10u));
        add(cs, BBC_ITEM_TEXT, RANK_FPS, 1, text);
    }
}

/* Cells a group takes, with its gaps. */
static unsigned group_cells(const cands_t *cs, int right)
{
    unsigned total = 0;
    unsigned n = 0;

    for (unsigned i = 0; i < cs->n; i++)
    {
        if (cs->c[i].kept != 0 && cs->c[i].right == right)
        {
            total += cs->c[i].item.w + (n++ != 0u ? BBC_ITEM_GAP : 0u);
        }
    }
    return total;
}

void bbc_status_items(const bbc_status_view_t *v, unsigned width_cells,
                      bbc_status_items_t *out)
{
    cands_t cs;
    unsigned x;

    memset(&cs, 0, sizeof cs);
    memset(out, 0, sizeof *out);
    build_items(v, &cs);
    /* Drop the lowest rank until both groups fit with a gap between. */
    while (group_cells(&cs, 0) + group_cells(&cs, 1) + BBC_ITEM_GAP + 2u >
           width_cells)
    {
        cand_t *low = NULL;

        for (unsigned i = 0; i < cs.n; i++)
        {
            if (cs.c[i].kept != 0 && (low == NULL || cs.c[i].rank < low->rank))
            {
                low = &cs.c[i];
            }
        }
        if (low == NULL)
        {
            break;
        }
        low->kept = 0;
    }
    x = 1u;
    for (unsigned i = 0; i < cs.n; i++)
    {
        if (cs.c[i].kept != 0 && cs.c[i].right == 0)
        {
            cs.c[i].item.x = (uint16_t)x;
            x += cs.c[i].item.w + BBC_ITEM_GAP;
        }
    }
    x = width_cells > 1u ? width_cells - 1u : 0u;
    for (unsigned i = cs.n; i-- > 0u;)
    {
        if (cs.c[i].kept != 0 && cs.c[i].right != 0)
        {
            x = x >= cs.c[i].item.w ? x - cs.c[i].item.w : 0u;
            cs.c[i].item.x = (uint16_t)x;
            x = x >= BBC_ITEM_GAP ? x - BBC_ITEM_GAP : 0u;
        }
    }
    for (unsigned i = 0; i < cs.n; i++)
    {
        if (cs.c[i].kept != 0)
        {
            out->item[out->count++] = cs.c[i].item;
        }
    }
}

int bbc_status_item_equal(const bbc_status_item_t *a, const bbc_status_item_t *b)
{
    return a->kind == b->kind && a->led == b->led && a->attr == b->attr &&
           a->stick == b->stick && a->x == b->x && a->w == b->w &&
           strcmp(a->text, b->text) == 0;
}
