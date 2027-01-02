#include "bbc_machine_internal.h"
#include "bbc_timing.h"
#include "../shared/acorn_oc_reference.h"

#include <stdlib.h>
#include <string.h>

static uint8_t system_slow_read(bbc_machine_t *m, const via6522_t *v)
{
    if (m->rtc_ce != 0 && m->via_latch[2] != 0u &&
        m->via_latch[1] != 0u)
    {
        return bbc_rtc_read(m);
    }
    if (m->via_latch[3] == 0u)
    {
        int ikn = (int)(v->ora & 0x7Fu);
        return (uint8_t)((v->ora & 0x7Fu) |
                         (bbc_key_is_down(m, ikn) ? 0x80u : 0u));
    }
    if (m->rtc_ce != 0 && m->via_latch[2] != 0u)
    {
        return (uint8_t)(v->ora | 0x80u);
    }
    return v->ora;
}

/* Copy the display memory the picture can read, from the lowest address its
 * registers reach up to &7FFF, into the log. A bank is copied once from the
 * top down, so a register change in the picture only adds what it newly
 * reaches. The ring of a bitmap mode wraps back to the screen base, and MODE 7
 * lives at &7C00, so a text screen costs 1 KB, not the 32 KB of the address
 * space. */
static void video_latch_window(bbc_machine_t *m, bbc_vidlog_t *log)
{
    unsigned lo = 0x7C00u;
    int shadow = display_shadow(m);

    if ((m->video_ula_control & 0x02u) == 0u)
    {
        unsigned wrap = bbc_video_wrap_size(m->via_latch[4] |
                                            (m->via_latch[5] << 1));
        unsigned start = ((((unsigned)m->crtc[12] << 8) | m->crtc[13]) << 3) &
                         0xFFFFu;

        lo = 0x8000u - wrap;
        if (start < lo)
        {
            lo = start;
        }
    }
    if (shadow == 0 || lo < 0x3000u)
    {
        if (lo < log->ram_lo)
        {
            memcpy(log->ram + lo, m->base + lo, log->ram_lo - lo);
            log->ram_lo = (uint16_t)lo;
        }
    }
    if (shadow != 0)
    {
        unsigned from = lo < 0x3000u ? 0x3000u : lo;

        if (from < log->shadow_lo)
        {
            memcpy(log->shadow_ram + (from - 0x3000u),
                   m->lynne + (from - 0x3000u), log->shadow_lo - from);
            log->shadow_lo = (uint16_t)from;
        }
    }
}

/* Append a change to the frame log. */
void bbc_video_note(bbc_machine_t *m, bbc_vev_kind_t kind, uint8_t reg,
                    uint8_t value)
{
    bbc_vidlog_t *log = &m->vlog[m->vlog_cur];

    if (kind != BBC_VEV_PALETTE && (kind != BBC_VEV_CRTC || reg == 12u || reg == 13u))
    {
        video_latch_window(m, log);
    }
    if (log->count >= BBC_VIDLOG_EVENTS)
    {
        log->overflow = 1;
        return;
    }
    log->ev[log->count].cycle = (uint32_t)(m->cycles - m->vlog_start);
    log->ev[log->count].kind = (uint8_t)kind;
    log->ev[log->count].reg = reg;
    log->ev[log->count].value = value;
    log->count++;
}

/* Start a picture, which runs from one vertical sync to the next: the log of
 * the one just ended becomes the one the renderer reads and the state now is
 * the new picture's starting point. */
static void video_frame_start(bbc_machine_t *m)
{
    bbc_vidlog_t *log;
    uint32_t wrchv = (uint32_t)m->base[0x020E] |
                     ((uint32_t)m->base[0x020F] << 8);

    m->wrch_target = wrchv >= 0xC000u && wrchv < 0xFC00u ? wrchv : 0x10000u;
    m->vlog_cur ^= 1u;
    log = &m->vlog[m->vlog_cur];
    memcpy(log->crtc, m->crtc, sizeof(log->crtc));
    log->ula_control = m->video_ula_control;
    memcpy(log->palette, m->video_ula_palette, sizeof(log->palette));
    log->latch[0] = m->via_latch[4];
    log->latch[1] = m->via_latch[5];
    log->shadow = (uint8_t)display_shadow(m);
    log->overflow = 0;
    log->count = 0;
    log->exact = (uint8_t)bbc_crtc_running(&m->video);
    log->model = m->video;
    log->ram_lo = 0x8000u;
    log->shadow_lo = 0x8000u;
    video_latch_window(m, log);
    m->vlog_start = m->cycles;
}

#define VIDEO_EVENTS (BBC_CRTC_VSYNC_ON | BBC_CRTC_VSYNC_OFF)

/* Longest wait for vertical sync. Registers that never reach it (R7 beyond
 * R4) are treated as a picture boundary this far on, like an unprogrammed
 * part. */
#define VIDEO_SYNC_LIMIT (2u * BBC_MACHINE_FIELD_CYCLES)

/* Vertical sync reaches CA1 of the system VIA, which latches the edge the
 * PCR selects. An outside edge only sets flags or stops a shift; it never
 * starts an event, so the held due time is at worst early and needs no
 * settle. */
static void video_set_ca1(bbc_machine_t *m, int level)
{
    via6522_set_ca1(&m->sysvia, level);
}

/* Lines one planning pass steps through at most. A program that writes the
 * timing registers with a very short line would otherwise make each write
 * walk thousands of lines; the pass stops there and plans again from where
 * it reached. */
#define VIDEO_PLAN_LINES 512u

/* Nothing found yet: plan again at video_due. */
#define VIDEO_REPLAN 0x80u

/* Find the next CRTC event on a copy of the counters, so a register write
 * before it can still change the answer. While R0 or R4 are zero the frame
 * keeps the 40000 cycle period of an unprogrammed part. */
static void video_schedule(bbc_machine_t *m)
{
    if (bbc_crtc_running(&m->video))
    {
        bbc_crtc_t peek = m->video;
        uint64_t limit = m->cycles + VIDEO_SYNC_LIMIT;
        unsigned n;

        m->video_flags = VIDEO_REPLAN;
        m->video_due = peek.origin;
        for (n = 0; n < VIDEO_PLAN_LINES; n++)
        {
            uint32_t len = bbc_crtc_line_cycles(&peek);
            unsigned f;

            if (peek.origin + len > limit)
            {
                m->video_flags = 0;
                m->video_due = limit;
                break;
            }
            f = bbc_crtc_end_line(&peek) & VIDEO_EVENTS;
            peek.origin += len;
            m->video_due = peek.origin;
            if (f != 0u)
            {
                m->video_flags = (uint8_t)f;
                break;
            }
        }
    }
    else
    {
        m->video_flags = 0;
        m->video_due = (m->cycles / BBC_MACHINE_FIELD_CYCLES + 1u) *
                       BBC_MACHINE_FIELD_CYCLES;
    }
}

/* Bring the counters up to the current cycle before a register changes. */
static void video_catch_up(bbc_machine_t *m)
{
    if (bbc_crtc_running(&m->video))
    {
        bbc_crtc_run_to(&m->video, m->cycles, 0, NULL, NULL);
    }
}

static void video_start_model(bbc_machine_t *m)
{
    bbc_crtc_t *c = &m->video;

    c->vc = 0;
    c->sc = 0;
    c->adjust = 0;
    c->vsync_left = 0;
    c->line = 0;
    c->ma = c->ma_row = (uint16_t)((c->r[12] << 8 | c->r[13]) & 0x3FFFu);
    c->vdispen = c->r[6] != 0;
    c->origin = m->cycles;
}

static void video_clock(bbc_machine_t *m)
{
    m->video.char_cycles = (m->video_ula_control & 0x10u) != 0u ? 1u : 2u;
}

/* Registers whose value changes when the next event happens. */
static int video_timing_reg(unsigned reg)
{
    return reg <= 9u && reg != 1u && reg != 2u && reg != 6u;
}

/* The counters start from the registers as they stand: after a reset, or
 * when R0 and R4 first become non-zero. */
static void video_reset(bbc_machine_t *m)
{
    unsigned i;

    bbc_crtc_reset(&m->video, m->cycles);
    for (i = 0; i < 16; i++)
    {
        bbc_crtc_write(&m->video, i, m->crtc[i]);
    }
    video_clock(m);
    m->sysvia.ca1_in = 0;
    video_start_model(m);
    video_frame_start(m);
    video_schedule(m);
}

static void video_event(bbc_machine_t *m)
{
    if (m->model == BBC_MODEL_MASTER128)
    {
        bbc_rtc_run(m);
    }
    if (!bbc_crtc_running(&m->video))
    {
        m->sysvia.ifr |= 0x02u;
        m->fields++;
        video_frame_start(m);
    }
    else
    {
        unsigned flags = m->video_flags;

        bbc_crtc_run_to(&m->video, m->cycles, VIDEO_EVENTS, NULL, NULL);
        if (flags == VIDEO_REPLAN)
        {
            video_schedule(m);
            return;
        }
        if (flags == 0u)
        {
            m->fields++;
            video_frame_start(m);
        }
        if ((flags & BBC_CRTC_VSYNC_OFF) != 0u)
        {
            video_set_ca1(m, 0);
        }
        if ((flags & BBC_CRTC_VSYNC_ON) != 0u)
        {
            video_set_ca1(m, 1);
            m->fields++;
            video_frame_start(m);
        }
    }
    video_schedule(m);
}

void bbc_video_crtc_write(bbc_machine_t *m, uint8_t value)
{
    unsigned reg = m->crtc_address & 0x1Fu;
    int was;

    if (m->crtc[reg] == value)
    {
        return;
    }
    if (reg >= 18)
    {
        m->crtc[reg] = value;
        return;
    }
    was = bbc_crtc_running(&m->video);
    video_catch_up(m);
    m->crtc[reg] = value;
    bbc_video_note(m, BBC_VEV_CRTC, (uint8_t)reg, value);
    bbc_crtc_write(&m->video, reg, value);
    if (!was && bbc_crtc_running(&m->video))
    {
        video_start_model(m);
        m->fields++;
        video_frame_start(m);
        video_schedule(m);
    }
    else if (was != bbc_crtc_running(&m->video) ||
             (was != 0 && video_timing_reg(reg)))
    {
        video_schedule(m);
    }
}

void bbc_video_ula_write(bbc_machine_t *m, uint8_t value)
{
    uint8_t changed = (uint8_t)(m->video_ula_control ^ value);

    if (changed == 0u)
    {
        return;
    }
    if ((changed & 0x10u) != 0u)
    {
        video_catch_up(m);
    }
    m->video_ula_control = value;
    bbc_video_note(m, BBC_VEV_ULA, 0, value);
    if ((changed & 0x10u) != 0u)
    {
        video_clock(m);
        video_schedule(m);
    }
}

void bbc_video_palette_write(bbc_machine_t *m, uint8_t value)
{
    unsigned idx = (value >> 4) & 0x0Fu;

    if (m->video_ula_palette[idx] != value)
    {
        m->video_ula_palette[idx] = value;
        bbc_video_note(m, BBC_VEV_PALETTE, 0, value);
    }
}

void bbc_video_acccon_write(bbc_machine_t *m, uint8_t value)
{
    int was = display_shadow(m);

    m->acccon = value;
    if (display_shadow(m) != was)
    {
        bbc_video_note(m, BBC_VEV_SHADOW, 0, (uint8_t)!was);
    }
}

static void system_via_port_b_write(bbc_machine_t *m, via6522_t *v,
                                    uint8_t value)
{
    int idx = value & 7;
    int ce = (value & 0x40u) != 0u ? 1 : 0;
    int as = (value & 0x80u) != 0u ? 1 : 0;
    uint8_t was = m->via_latch[idx];

    v->orb = value;
    m->via_latch[idx] = (uint8_t)((value >> 3) & 1u);
    if (idx >= 4 && idx <= 5 && m->via_latch[idx] != was)
    {
        bbc_video_note(m, BBC_VEV_LATCH, (uint8_t)idx, m->via_latch[idx]);
    }
    if (idx == 0 && was != 0u && m->via_latch[0] == 0u)
    {
        bbc_sound_bus_write(m, v);
    }
    if (m->model != BBC_MODEL_MASTER128)
    {
        return;
    }
    if (ce != 0 && m->rtc_as != 0 && as == 0)
    {
        m->rtc_address = (uint8_t)(v->ora & 0x3Fu);
    }
    m->rtc_ce = ce;
    m->rtc_as = as;
}

/* Take the levels now on the wires as the ones already seen, so that the
 * edge trackers do not report a change that never happened. */
void bbc_user_port_sync(bbc_machine_t *m)
{
    const via6522_t *v = &m->uservia;

    m->user_seen_pb = (uint8_t)((v->orb & v->ddrb) | (uint8_t)~v->ddrb);
    m->user_seen_clk = (uint8_t)via6522_cb1_level(v);
    m->user_seen_cb2 = (uint8_t)via6522_cb2_level(v);
    m->user_seen_ca2 = 1u;
    m->uservia.clk_seen = m->user_seen_clk;
}

static void user_port_notify(bbc_machine_t *m);
static uint8_t user_port_pins(void *ctx, int port_b);

static void user_port_wires(void *ctx)
{
    user_port_notify((bbc_machine_t *)ctx);
}

/* Nothing drives the clock line while both ends are inputs; a card socket
 * holds it high. */
static uint8_t system_pins(void *ctx, int port_b);

static void user_port_reset(bbc_machine_t *m)
{
    m->sysvia.pins = system_pins;
    m->sysvia.pins_ctx = m;
    m->uservia.pb6_in = 1u; /* nothing pulls PB6 low */
    m->uservia.pb1_is_clock = 1;
    m->uservia.wires = user_port_wires;
    m->uservia.wires_ctx = m;
    m->uservia.pins = user_port_pins;
    m->uservia.pins_ctx = m;
    m->user_in_notify = 0;
    m->user_cb1_pinned = m->mmc_attached != 0 || m->amx_attached != 0;
    m->uservia.cb1_ext = (uint8_t)(m->mmc_attached != 0);
    if (m->mmc_attached != 0)
    {
        m->uservia.cb2_ext = (uint8_t)sdcard_miso(&m->mmc_card);
    }
    if (m->amx_attached != 0)
    {
        bbc_amx_reset(&m->amx);
        m->uservia.cb1_ext = m->amx.cb1;
        m->uservia.cb2_ext = m->amx.cb2;
    }
    bbc_user_port_sync(m);
}

/* CA2 rising after a low output is the printer strobe: the byte on port A
 * is taken, and the printer acknowledges on CA1 if it is set to. */
static void printer_strobe(bbc_machine_t *m)
{
    if (m->printer_len < sizeof(m->printer_bytes))
    {
        m->printer_bytes[m->printer_len++] = m->uservia.ora;
    }
    m->printer_strobes++;
    if (m->printer_ack != 0)
    {
        m->printer_ack_pending = 1;
        m->printer_ack_due = m->cycles + 100u;
    }
    else
    {
        m->printer_pending = 1;
    }
}

static void user_port_notify(bbc_machine_t *m)
{
    const via6522_t *v = &m->uservia;
    /* An input CA2 is no strobe source. */
    uint8_t ca2 = (v->pcr & 0x08u) != 0u ? (uint8_t)via6522_ca2_level(v) : 1u;
    uint8_t pb = (uint8_t)((v->orb & v->ddrb) | (uint8_t)~v->ddrb);
    uint8_t clk = (uint8_t)via6522_cb1_level(v);
    uint8_t cb2 = (uint8_t)via6522_cb2_level(v);

    if (ca2 != m->user_seen_ca2)
    {
        uint8_t was = m->user_seen_ca2;

        m->user_seen_ca2 = ca2;
        if (was == 0u)
        {
            printer_strobe(m);
        }
    }
    if (pb == m->user_seen_pb && clk == m->user_seen_clk &&
        cb2 == m->user_seen_cb2)
    {
        return;
    }
    m->user_seen_pb = pb;
    m->user_seen_clk = clk;
    m->user_seen_cb2 = cb2;
    if (m->user_dev.lines != NULL && m->user_in_notify == 0)
    {
        m->user_in_notify = 1;
        m->user_dev.lines(m->user_dev.ctx, pb, clk, cb2);
        m->user_in_notify = 0;
    }
}

/* IRB: driven pins read their latch, the others the outside level. The
 * clock wire shows on PB1. */
static inline __attribute__((always_inline)) uint8_t
user_port_b_pins(const bbc_machine_t *m, const via6522_t *v)
{
    uint8_t pins = 0xFFu;
    uint8_t clk;

    if (m->user_dev.port_b_in != NULL)
    {
        pins = m->user_dev.port_b_in(m->user_dev.ctx);
    }
    /* An open clock wire reads high. */
    clk = m->user_cb1_pinned != 0 || via6522_cb1_driven(v) != 0 ||
                  (v->ddrb & 0x02u) != 0u
              ? (uint8_t)via6522_cb1_level(v)
              : 1u;
    pins = (uint8_t)((pins & ~0x02u) | (uint8_t)(clk << 1));
    pins &= (uint8_t)(0xBFu | (uint8_t)(v->pb6_in << 6));
    return (uint8_t)((v->orb & v->ddrb) | (pins & (uint8_t)~v->ddrb));
}

static inline __attribute__((always_inline)) uint8_t
user_port_b_read(const bbc_machine_t *m, const via6522_t *v)
{
    return via6522_pb7_merge(
        v, via6522_port_b_latched(v, user_port_b_pins(m, v)));
}

/* The pins a CA1 or CB1 edge latches on the user VIA. */
static uint8_t user_port_pins(void *ctx, int port_b)
{
    const bbc_machine_t *m = (const bbc_machine_t *)ctx;

    return port_b != 0 ? user_port_b_pins(m, &m->uservia) : m->uservia.ora;
}

/* System VIA IRB: PB0-3 and any other output bit read the latch, the inputs
 * the pins. PB4 and PB5 are the joystick fire buttons; PB6 and PB7 are the
 * speech chip's lines, which float high with none fitted. */
static uint8_t system_port_b_pins(const bbc_machine_t *m, const via6522_t *v)
{
    /* Without a system ROM (no-ROM stub mode) the register is a plain latch. */
    if (m->system_rom_active == 0)
    {
        return v->orb;
    }
    return (uint8_t)((v->orb & v->ddrb) | ((uint8_t)~m->fire_pb & (uint8_t)~v->ddrb));
}

static uint8_t system_port_b_read(const bbc_machine_t *m, const via6522_t *v)
{
    return via6522_pb7_merge(
        v, via6522_port_b_latched(v, system_port_b_pins(m, v)));
}

/* The levels a CA1 or CB1 edge latches into IRA or IRB. Port A is the slow
 * bus: the keyboard row, or the RTC's register without clearing its flags. */
static uint8_t system_pins(void *ctx, int port_b)
{
    const bbc_machine_t *m = (const bbc_machine_t *)ctx;
    const via6522_t *v = &m->sysvia;

    if (port_b != 0)
    {
        return system_port_b_pins(m, v);
    }
    if (m->system_rom_active == 0 || m->via_latch[3] != 0u)
    {
        return v->ora;
    }
    return (uint8_t)((v->ora & 0x7Fu) |
                     (bbc_key_is_down(m, (int)(v->ora & 0x7Fu)) ? 0x80u : 0u));
}

uint8_t bbc_via_read(bbc_machine_t *m, via6522_t *v, uint8_t offset,
                     int is_user)
{
    uint8_t value = 0xFFu;

    bbc_via_sync(m, v);
    switch (offset)
    {
    case 0x0:
        if (is_user != 0)
        {
            value = user_port_b_read(m, v);
        }
        else
        {
            value = system_port_b_read(m, v);
        }
        via6522_port_b_access(v, 0);
        break;
    case 0x1:
    case 0xF:
        value = (is_user == 0 && m->system_rom_active != 0)
                    ? via6522_port_a_latched(v, system_slow_read(m, v))
                    : via6522_port_a_latched(v, v->ora);
        if (offset == 0x1u)
        {
            via6522_port_a_access(v, 1);
        }
        break;
    default:
        value = via6522_read(v, offset, 1);
        break;
    }
    bbc_via_settle(m);
    return value;
}

/* The registers as stored. Port B and A are the output latches (system VIA
 * port A is not the keyboard and RTC bus), so nothing is scanned or cleared. */
uint8_t bbc_via_peek(const bbc_machine_t *m, const via6522_t *v,
                     uint8_t offset, int is_user)
{
    switch (offset)
    {
    case 0x0:
        if (is_user != 0)
        {
            return user_port_b_read(m, v);
        }
        return system_port_b_read(m, v);
    case 0x1:
    case 0xF:
        return v->ora;
    default:
    {
        /* The counters as of now, without moving the VIA or its wires. */
        via6522_t t = *v;

        t.wires = NULL;
        via6522_run_to(&t, m->cycles >> 1);
        return via6522_read(&t, offset, 0);
    }
    }
}

void bbc_via_write(bbc_machine_t *m, via6522_t *v, uint8_t offset,
                   uint8_t value, int is_user)
{
    bbc_via_sync(m, v);
    switch (offset)
    {
    case 0x0:
        if (is_user == 0 && m->system_rom_active != 0)
        {
            system_via_port_b_write(m, v, value);
        }
        else
        {
            v->orb = value;
        }
        via6522_port_b_access(v, 1);
        via6522_wire_update(v);
        break;
    case 0x1:
    case 0xF:
        if (offset == 0x1u)
        {
            via6522_port_a_access(v, 1);
        }
        v->ora = value;
        if (is_user == 0 && m->system_rom_active != 0 &&
            m->via_latch[0] == 0u)
        {
            bbc_sound_bus_write(m, v);
        }
        if (is_user == 0 && m->system_rom_active != 0 &&
            m->via_latch[3] == 0u &&
            bbc_key_any_in_column(m, (int)(value & 0x0Fu)) != 0)
        {
            v->ifr |= 0x01u;
        }
        if (is_user == 0 && m->system_rom_active != 0 &&
            m->rtc_ce != 0 && m->via_latch[2] != 0u &&
            m->via_latch[1] == 0u)
        {
            bbc_rtc_write(m, value);
        }
        break;
    case 0x3:
    {
        uint8_t old_bus = (uint8_t)((v->ora & v->ddra) | (uint8_t)~v->ddra);

        via6522_write(v, offset, value);
        /* Turning Port A pins to outputs changes the bus under a held
         * write enable. */
        if (is_user == 0 && m->system_rom_active != 0 &&
            m->via_latch[0] == 0u &&
            (uint8_t)((v->ora & v->ddra) | (uint8_t)~v->ddra) != old_bus)
        {
            bbc_sound_bus_write(m, v);
        }
        break;
    }
    default:
        if (offset >= 0xBu && offset <= 0xEu)
        {
            /* The control registers; the data and timer writes are too
             * frequent to be worth a branch. */
            DEVTRACE(DEVTRACE_VIA, DEVTRACE_WRITE, (is_user << 8) | offset,
                     value);
        }
        via6522_write(v, offset, value);
        break;
    }
    bbc_via_settle(m);
}

void bbc_ula_write(bbc_machine_t *m, uint8_t value)
{
    m->ula = value;
    int motor_was = m->cassette_motor;

    m->cassette_motor = (value & 0x80u) != 0u ? 1 : 0;
    if (m->cassette_motor != motor_was)
    {
        DEVTRACE(DEVTRACE_TAPE, DEVTRACE_MOTOR, m->cassette_motor, 0);
    }
    if (m->cassette_motor != 0 && motor_was == 0)
    {
        /* Recording restarts at each motor-on edge. */
        m->tape_out_level0 = m->tape_out_level;
        m->tape_out.count = 0;
        m->tape_out_u = 0;
        m->tape_out_next_u = 0;
        m->tape_out_recorded = 1;
    }
    if (m->cassette_motor == 0 && motor_was != 0)
    {
        tape_writer_stop(&m->tape_wr);
    }
    if (m->cassette_motor == 0 || (value & 0x40u) != 0u)
    {
        m->tape_high_run = 0;
        bbc_acia_set_dcd(m, 0);
    }
}

static int use_lynne(const bbc_machine_t *m, uint16_t addr)
{
    if (addr < 0x3000u || addr > 0x7FFFu)
    {
        return 0;
    }
    if ((m->acccon & 0x04u) != 0u)
    {
        return 1;
    }
    if ((m->acccon & 0x02u) != 0u && m->access_fetch == 0 &&
        m->prev_fetch_hazel != 0)
    {
        return 1;
    }
    return 0;
}

/* WD1770 drive control latches. Bits 0 and 1 select drive 0 or 1 on both.
 * The Master's at &FE24 has bit 2 low for reset, bit 4 for the side and
 * bit 5 for single density; Acorn's B+ interface at &FE80 has bit 2 for the
 * side, bit 3 for single density and bit 5 low for reset. */
void bbc_drive_control_write(bbc_machine_t *m, uint8_t value)
{
    int unit = (value & 1u) != 0u ? 0 : (value & 2u) != 0u ? 1 : -1;
    int bplus = m->model == BBC_MODEL_BPLUS;
    uint8_t side = bplus ? 0x04u : 0x10u;
    uint8_t single = bplus ? 0x08u : 0x20u;
    uint8_t run = bplus ? 0x20u : 0x04u;

    m->drive_control = value;
    wd1770_select(&m->wdc, unit, (value & side) != 0u, (value & single) == 0u,
                  m->cycles);
    if ((value & run) == 0u)
    {
        wd1770_reset(&m->wdc);
    }
}

/* The 1 MHz bus pages. Out of line: nothing is fitted on most machines. */
static __attribute__((noinline)) uint8_t bus_read(bbc_machine_t *m, uint16_t addr)
{
    uint8_t v;

    return m->bus != NULL && bus1m_read(m->bus, addr, m->cycles, 1, &v) ? v
                                                                       : 0xFFu;
}

static __attribute__((noinline)) void bus_write(bbc_machine_t *m, uint16_t addr,
                                                uint8_t value)
{
    if (m->bus != NULL)
    {
        (void)bus1m_write(m->bus, addr, value, m->cycles);
    }
}

/* Model B: 32 KB RAM, one sideways bank from ROMSEL, MOS 1.20 at &C000.
 * SHEILA devices repeat through their blocks. Unconnected addresses read
 * back the floating bus, which holds the high byte of the address. */
static uint8_t mem_read_b(bbc_machine_t *m, uint16_t addr)
{
    if (addr < 0x8000u)
    {
        if (m->xmode != 0 && (addr >= 0x3000u || m->xmode == 2))
        {
            return m->xram[addr];
        }
        return m->base[addr];
    }
    if (addr < 0xC000u)
    {
        int slot = m->romsel & 0x0Fu;
        return bbc_slot_read(m, slot, (uint16_t)(addr - 0x8000u), (uint8_t)(addr >> 8));
    }
    if (addr < 0xFC00u || addr >= 0xFF00u)
    {
        return m->system_rom_active != 0 ? m->system_rom[addr - 0xC000u]
                                         : m->stub[addr & 0xFFu];
    }
    if (addr < 0xFE00u)
    {
        uint8_t v;

        if (m->bus != NULL && bus1m_read(m->bus, addr, m->cycles, 1, &v))
        {
            return v;
        }
        return (uint8_t)(addr >> 8);
    }
    switch (addr & 0xFFE0u)
    {
    case 0xFE00u:
        if (addr < 0xFE08u)
        {
            return (addr & 1u) == 0u
                       ? m->crtc_address
                       : bbc_crtc_read(&m->video, m->crtc_address & 0x1Fu);
        }
        return addr < 0xFE10u ? bbc_acia_read(m, addr) : 0xFEu;
    case 0xFE80u:
        return i8271_read(&m->fdc, addr & 7u, m->cycles);
    case 0xFEC0u:
        return bbc_adc_read(&m->adc, addr & 3u);
    case 0xFE40u:
        return bbc_via_read(m, &m->sysvia, (uint8_t)(addr & 0x0Fu), 0);
    case 0xFE60u:
        return bbc_via_read(m, &m->uservia, (uint8_t)(addr & 0x0Fu), 1);
    case 0xFEE0u:
        return addr < 0xFEE8u && m->tube != NULL
                   ? tube_host_read(m->tube, addr & 7u, m->cycles, 1)
                   : 0xFEu;
    default:
        return 0xFEu;
    }
}

/* The writes a plain base[addr] store does not cover: 16K mirroring and a
 * main-RAM board. */
static void mem_write_bx(bbc_machine_t *m, uint16_t addr, uint8_t value)
{
    if (m->xmode != 0 && (addr >= 0x3000u || m->xmode == 2))
    {
        m->xram[addr] = value;
        return;
    }
    m->base[addr] = value;
    if (m->ram16 != 0)
    {
        m->base[addr ^ 0x4000u] = value;
    }
}

/* A write to ROM space that a main-RAM board decodes as its switch. */
static void xram_latch(bbc_machine_t *m, uint16_t addr)
{
    switch (m->xlatch)
    {
    case BBC_XRAM_WE32K:
        if (addr >= 0xFFFCu && addr != 0xFFFDu)
        {
            m->xmode = addr == 0xFFFCu ? 2 : addr == 0xFFFFu ? 1 : 0;
        }
        break;
    case BBC_XRAM_ARIES:
        if (addr >= 0xFFFEu)
        {
            m->xmode = addr == 0xFFFFu ? 1 : 0;
        }
        break;
    default:
        if (addr == 0xD000u || addr == 0xC000u)
        {
            m->xmode = addr == 0xD000u ? 1 : 0;
        }
        break;
    }
}

static void mem_write_b(bbc_machine_t *m, uint16_t addr, uint8_t value)
{
    if (addr < 0x8000u)
    {
        if (m->bx != 0)
        {
            mem_write_bx(m, addr, value);
            return;
        }
        m->base[addr] = value;
        return;
    }
    if (addr < 0xC000u)
    {
        int slot = m->romsel & 0x0Fu;
        if (m->slot_kind[slot] == SLOT_RAM)
        {
            m->slots[slot][addr - 0x8000u] = value;
        }
        return;
    }
    if (addr >= 0xFC00u && addr < 0xFE00u && m->bus != NULL &&
        bus1m_write(m->bus, addr, value, m->cycles))
    {
        return;
    }
    if (addr < 0xFE00u || addr >= 0xFF00u)
    {
        if (m->xlatch != 0)
        {
            xram_latch(m, addr);
        }
        return;
    }
    switch (addr & 0xFFF0u)
    {
    case 0xFE00u:
        if (addr < 0xFE08u)
        {
            if ((addr & 1u) == 0u)
            {
                m->crtc_address = value;
            }
            else
            {
                bbc_video_crtc_write(m, value);
            }
        }
        else
        {
            bbc_acia_write(m, addr, value);
        }
        return;
    case 0xFE10u:
        if (addr < 0xFE18u)
        {
            bbc_ula_write(m, value);
        }
        return;
    case 0xFE20u:
        if ((addr & 1u) == 0u)
        {
            bbc_video_ula_write(m, value);
        }
        else
        {
            bbc_video_palette_write(m, value);
        }
        return;
    case 0xFE30u:
        m->romsel = (uint8_t)(value & 0x0Fu);
        return;
    case 0xFE40u:
    case 0xFE50u:
        bbc_via_write(m, &m->sysvia, (uint8_t)(addr & 0x0Fu), value, 0);
        return;
    case 0xFE60u:
    case 0xFE70u:
        bbc_via_write(m, &m->uservia, (uint8_t)(addr & 0x0Fu), value, 1);
        return;
    case 0xFE80u:
    case 0xFE90u:
        i8271_write(&m->fdc, addr & 7u, value, m->cycles);
        return;
    case 0xFEC0u:
    case 0xFED0u:
        bbc_adc_write_sync(m, addr & 3u, value);
        return;
    case 0xFEE0u:
        if (addr < 0xFEE8u && m->tube != NULL)
        {
            tube_host_write(m->tube, addr & 7u, value, m->cycles);
        }
        return;
    default:
        return;
    }
}

/* B+: the Model B map with 64 KB. Bit 7 of &FE34 shows the 20 KB shadow
 * screen (kept in LYNNE), and the MOS VDU code in &C000-&DFFF, or code in
 * the paged RAM at &A000-&AFFF, then reaches it in place of main RAM at
 * &3000-&7FFF. Bit 7 of ROMSEL pages 12 KB of RAM (ANDY then HAZEL) in at
 * &8000-&AFFF. The WD1770 is at &FE84 with its control latch at &FE80. */
static int bplus_shadow(const bbc_machine_t *m, uint16_t addr)
{
    return addr >= 0x3000u && addr < 0x8000u && (m->acccon & 0x80u) != 0u &&
           m->access_fetch == 0 &&
           (m->prev_fetch_hazel != 0 ||
            (m->prev_fetch_paged != 0 && (m->romsel & 0x80u) != 0u));
}

static uint8_t *bplus_paged(bbc_machine_t *m, uint16_t addr)
{
    if (addr < 0x8000u || addr >= 0xB000u || (m->romsel & 0x80u) == 0u)
    {
        return NULL;
    }
    return addr < 0x9000u ? &m->andy[addr - 0x8000u]
                          : &m->hazel[addr - 0x9000u];
}

static uint8_t mem_read_bplus(bbc_machine_t *m, uint16_t addr)
{
    uint8_t *paged = bplus_paged(m, addr);

    if (bplus_shadow(m, addr))
    {
        return m->lynne[addr - 0x3000u];
    }
    if (paged != NULL)
    {
        return *paged;
    }
    if ((addr & 0xFFE0u) == 0xFE80u)
    {
        return (addr & 4u) != 0u ? wd1770_read(&m->wdc, addr & 3u, m->cycles)
                                 : 0xFEu;
    }
    return mem_read_b(m, addr);
}

static void mem_write_bplus(bbc_machine_t *m, uint16_t addr, uint8_t value)
{
    uint8_t *paged = bplus_paged(m, addr);

    if (bplus_shadow(m, addr))
    {
        m->lynne[addr - 0x3000u] = value;
    }
    else if (paged != NULL)
    {
        *paged = value;
    }
    else if ((addr & 0xFFF8u) == 0xFE30u)
    {
        if ((addr & 4u) != 0u)
        {
            bbc_video_acccon_write(m, value);
        }
        else
        {
            m->romsel = (uint8_t)(value & 0x8Fu);
        }
    }
    else if ((addr & 0xFFE0u) == 0xFE80u)
    {
        if ((addr & 4u) != 0u)
        {
            wd1770_write(&m->wdc, addr & 3u, value, m->cycles);
        }
        else
        {
            bbc_drive_control_write(m, value);
        }
    }
    else if ((addr & 0xFFF8u) != 0xFE38u)
    {
        mem_write_b(m, addr, value);
    }
}

/* Master: with ACCCON bit 6 (TST) set, &FC00-&FEFF reads the MOS ROM. */
static uint8_t master_os_read(const bbc_machine_t *m, uint16_t addr)
{
    return m->system_rom_active != 0 ? m->system_rom[addr - 0xC000u] : 0;
}

static inline __attribute__((always_inline)) uint8_t mem_read_for(bbc_machine_t *m, uint16_t addr,
                                                                    bbc_model_t model)
{
    if (model == BBC_MODEL_B)
    {
        return mem_read_b(m, addr);
    }
    if (model == BBC_MODEL_BPLUS)
    {
        return mem_read_bplus(m, addr);
    }
    if (addr >= 0xFF00u)
    {
        return m->system_rom_active != 0
                   ? m->system_rom[addr - 0xC000u]
                   : m->stub[addr - 0xFF00u];
    }
    if (addr >= 0xFE00u)
    {
        return (m->acccon & 0x40u) != 0u ? master_os_read(m, addr)
                                         : bbc_master_sheila_read(m, addr);
    }
    if (addr >= 0xE000u && addr <= 0xFBFFu)
    {
        return m->system_rom_active != 0
                   ? m->system_rom[addr - 0xC000u]
                   : 0;
    }
    if (addr >= 0xFC00u && addr <= 0xFDFFu)
    {
        /* FRED and JIM: the 1 MHz bus, or with IFJ set the cartridge that
         * ROMSEL bit 0 picks. No cartridge device reads back, and an empty
         * slot leaves the bus floating. */
        if ((m->acccon & 0x40u) != 0u)
        {
            return master_os_read(m, addr);
        }
        if ((m->acccon & 0x20u) == 0u)
        {
            return bus_read(m, addr);
        }
        if (m->msd_fitted != 0 && (addr == 0xFC80u || addr == 0xFC81u))
        {
            return addr == 0xFC80u ? sd_spi_read_data(&m->msd, m->cycles, 1)
                                   : sd_spi_read_status(&m->msd, m->cycles, 1);
        }
        return 0xFFu;
    }
    if (addr >= 0xC000u && addr <= 0xDFFFu)
    {
        if ((m->acccon & 0x08u) != 0u)
        {
            return m->hazel[addr - 0xC000u];
        }
        return m->system_rom_active != 0
                   ? m->system_rom[addr - 0xC000u]
                   : 0;
    }
    if (addr >= 0x8000u && addr <= 0xBFFFu)
    {
        if (addr <= 0x8FFFu && (m->romsel & 0x80u) != 0u)
        {
            return m->andy[addr - 0x8000u];
        }
        {
            int slot = m->romsel & 0x0Fu;
            return bbc_slot_read(m, slot, (uint16_t)(addr - 0x8000u), 0);
        }
    }
    if (addr >= 0x3000u && addr <= 0x7FFFu)
    {
        if (use_lynne(m, addr) != 0)
        {
            return m->lynne[addr - 0x3000u];
        }
        return m->base[addr];
    }
    if (addr >= 0x8000u)
    {
        return 0;
    }
    return m->base[addr];
}

#define mem_read(m, addr) mem_read_for((m), (addr), (m)->model)


/* A write to FRED or JIM. With IFJ (ACCCON bit 5) set it goes to the
 * cartridge ROMSEL bit 0 picks; an ABR's lock registers are the only device
 * behind it. Without IFJ it is the 1 MHz bus. */
static void master_fred_write(bbc_machine_t *m, uint16_t addr, uint8_t value)
{
    if ((m->acccon & 0x20u) != 0u && m->msd_fitted != 0 &&
        (addr == 0xFC80u || addr == 0xFC81u))
    {
        if (addr == 0xFC80u)
        {
            sd_spi_write_data(&m->msd, value, m->cycles);
        }
        else
        {
            sd_spi_write_status(&m->msd, value, m->cycles);
        }
    }
    if ((m->acccon & 0x20u) != 0u && addr >= 0xFCDCu && addr <= 0xFCDFu)
    {
        int cart = m->romsel & 1;

        if (m->abr[cart] != 0u)
        {
            bbc_slot_lock(m, m->abr[cart] - 1 + (int)((addr >> 1) & 1u),
                          (int)(addr & 1u));
        }
    }
    if ((m->acccon & 0x20u) != 0u && addr >= 0xFCFCu && addr <= 0xFCFEu)
    {
        aqr_t *q = &m->aqr[m->romsel & 1];

        if (q->first == 0u)
        {
            return;
        }
        if (addr == 0xFCFCu)
        {
            q->reg = value;
            aqr_load(q, m->slots[q->first - 1]);
        }
        else
        {
            bbc_slot_lock(m, q->first - 1, addr == 0xFCFEu);
            bbc_slot_lock(m, q->first, addr == 0xFCFEu);
        }
    }
}

static inline __attribute__((always_inline)) void mem_write_for(bbc_machine_t *m, uint16_t addr,
                                                                  uint8_t value, bbc_model_t model)
{
    if (model == BBC_MODEL_B)
    {
        mem_write_b(m, addr, value);
        return;
    }
    if (model == BBC_MODEL_BPLUS)
    {
        mem_write_bplus(m, addr, value);
        return;
    }
    if (addr >= 0xFF00u)
    {
        return;
    }
    if (addr >= 0xFE00u)
    {
        bbc_master_sheila_write(m, addr, value);
        return;
    }
    if (addr >= 0xFC00u && addr <= 0xFDFFu)
    {
        master_fred_write(m, addr, value);
        if ((m->acccon & 0x20u) == 0u)
        {
            bus_write(m, addr, value);
        }
        return;
    }
    if (addr >= 0xC000u && addr <= 0xDFFFu)
    {
        if ((m->acccon & 0x08u) != 0u)
        {
            m->hazel[addr - 0xC000u] = value;
        }
        return;
    }
    if (addr >= 0x8000u && addr <= 0xBFFFu)
    {
        if (addr <= 0x8FFFu && (m->romsel & 0x80u) != 0u)
        {
            m->andy[addr - 0x8000u] = value;
            return;
        }
        {
            int slot = m->romsel & 0x0Fu;
            if (m->slot_kind[slot] == SLOT_RAM)
            {
                m->slots[slot][addr - 0x8000u] = value;
            }
            else if (m->slot_kind[slot] == SLOT_RAM_AQR)
            {
                aqr_t *q = aqr_has(&m->aqr[0], slot) != 0 ? &m->aqr[0]
                                                          : &m->aqr[1];

                aqr_poke(q, m->slots[q->first - 1], addr - 0x8000u, value);
            }
        }
        return;
    }
    if (addr >= 0x3000u && addr <= 0x7FFFu)
    {
        if (use_lynne(m, addr) != 0)
        {
            m->lynne[addr - 0x3000u] = value;
        }
        else
        {
            m->base[addr] = value;
        }
        return;
    }
    if (addr >= 0x8000u)
    {
        return;
    }
    m->base[addr] = value;
}

#define mem_write(m, addr, value) mem_write_for((m), (addr), (value), (m)->model)

/* The Tube's host interrupt level is kept until the ULA says an input of it
 * has moved; asking for it takes several atomic loads. */
static __attribute__((noinline, cold)) void tube_irq_refresh(bbc_machine_t *m,
                                                             unsigned gen)
{
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    m->tube_irq = (uint8_t)(tube_ula_host_irq(&m->tube->ula) != 0);
    m->tube_irq_gen = gen;
}

static inline __attribute__((always_inline)) int tube_irq_line(bbc_machine_t *m)
{
    unsigned gen;

    if (!bbc_tube_visible(m))
    {
        return 0;
    }
    gen = tube_ula_line_gen(&m->tube->ula);
    if (gen != m->tube_irq_gen)
    {
        tube_irq_refresh(m, gen);
    }
    return m->tube_irq;
}

/* The parasite is caught up every BBC_TUBE_STEP host cycles. */
static __attribute__((noinline)) void tube_slice(bbc_machine_t *m)
{
    m->tube_due = BBC_TUBE_STEP;
    tube_run_to(m->tube, m->cycles);
}

static inline __attribute__((always_inline)) void tube_step(bbc_machine_t *m)
{
    if (--m->tube_due == 0u)
    {
        tube_slice(m);
    }
}

/* extras is a constant at each call: 0 in the loop of a machine with no Tube,
 * so that machine pays nothing for the Tube's steps and IRQ line. */
static inline __attribute__((always_inline)) void update_irq(bbc_machine_t *m,
                                                             int extras)
{
    int level = 0;

    if ((m->uservia.ifr & m->uservia.ier & 0x7Fu) != 0u ||
        (m->sysvia.ifr & m->sysvia.ier & 0x7Fu) != 0u ||
        bbc_acia_irq(m) != 0 || m->rtc_irq != 0u ||
        (m->model == BBC_MODEL_MASTER128 && (m->acccon & 0x80u) != 0u) ||
        (extras != 0 && m->tube != NULL && tube_irq_line(m)))
    {
        level = 1;
    }
    if (m->cpu_active != 0)
    {
        acorn_cpu_irq_level(&m->cpu, &m->last_irq, level);
    }
}

/* Only the ADC's CB1 pin reaches the VIA, and only when it changes. As for
 * CA1, the edge cannot bring the VIA's next event forward. */
static void adc_sync_cb1(bbc_machine_t *m)
{
    if (via6522_cb1_level(&m->sysvia) != m->adc.cb1)
    {
        via6522_set_cb1(&m->sysvia, m->adc.cb1);
    }
}

void bbc_adc_write_sync(bbc_machine_t *m, unsigned reg, uint8_t value)
{
    bbc_adc_write(&m->adc, reg, value, m->cycles);
    adc_sync_cb1(m);
}

void bbc_adc_finish(bbc_machine_t *m)
{
    bbc_adc_run(&m->adc, m->cycles);
    adc_sync_cb1(m);
}

static inline __attribute__((always_inline)) void fdc_tick(bbc_machine_t *m)
{
    int nmi;

    if (m->model == BBC_MODEL_B)
    {
        if (m->fdc.due <= m->cycles)
        {
            i8271_run(&m->fdc, m->cycles);
        }
        nmi = i8271_irq(&m->fdc);
    }
    else
    {
        if (m->wdc.due <= m->cycles)
        {
            wd1770_run(&m->wdc, m->cycles);
        }
        nmi = wd1770_nmi(&m->wdc);
    }
    if (m->cpu_active != 0)
    {
        acorn_cpu_nmi_level(&m->cpu, &m->last_nmi, nmi);
    }
}

/* The VIAs run on every second CPU cycle. Between their events only the
 * counters move, so they are run when one is due or a register is accessed. */
static __attribute__((noinline)) void via_event(bbc_machine_t *m)
{
    uint64_t t = m->cycles >> 1;

    via6522_run_to(&m->sysvia, t);
    via6522_run_to(&m->uservia, t);
    bbc_via_settle(m);
}

static inline __attribute__((always_inline)) void machine_tick(bbc_machine_t *m,
                                                               int extras)
{
    m->cycles++;
    bbc_key_events_tick(m);
    bbc_serial_rx_tick(m);
    if (m->adc.done <= m->cycles)
    {
        bbc_adc_finish(m);
    }
    fdc_tick(m);
    if (extras != 0 && m->tube != NULL)
    {
        tube_step(m);
    }
    if (m->cycles >= m->video_due)
    {
        video_event(m);
    }
    if (m->system_rom_active != 0 && m->via_latch[3] != 0u &&
        (m->cycles & 31u) == 0u && bbc_key_any_down(m) != 0)
    {
        m->sysvia.ifr |= 0x01u;
    }
    if (m->cycles >= m->via_due)
    {
        via_event(m);
    }
    if (m->tape_attached != 0 && m->cassette_motor != 0 &&
        (m->ula & 0x40u) == 0u)
    {
        bbc_cassette_tick(m);
    }
    if ((m->ula & 0x40u) == 0u &&
        (m->cassette_motor != 0 || m->acia_pending != 0 ||
         m->cas_tx_active != 0 || m->cas_tx_halves != 0u))
    {
        bbc_cassette_out_tick(m);
    }
    if (m->printer_ack_pending != 0 &&
        m->cycles >= m->printer_ack_due)
    {
        m->uservia.ifr |= 0x02u;
        m->printer_ack_pending = 0;
    }
    update_irq(m, extras);
}

/* One CPU tick. With hw set the hardware ticks too; clear, only the CPU
 * runs, for the extra ticks of an overclocked cycle. With sync clear the
 * IRQ line is taken as left by the previous machine_tick: the caller has
 * synced it before the first tick and nothing since has changed state
 * without a machine_tick after it. */
enum
{
    TICK_CPU_ONLY = 0,
    TICK_HARDWARE = 1,
    IRQ_AS_LEFT = 0,
    IRQ_RESYNC = 1
};

static inline __attribute__((always_inline)) void step_cpu(bbc_machine_t *m,
                                                          int extras, int hw,
                                                          int sync)
{
    qe6502_tick_t tick;
    uint8_t data;
    int is_fetch;

    if (m->cpu_active == 0)
    {
        return;
    }
    tick = m->tick;
    if (m->text_pending != 0)
    {
        /* An interrupt turns the fetched opcode into a BRK-like sequence that
         * reads the same address again; only a real instruction moves on. */
        m->text_pending = 0;
        if (tick.address == (uint16_t)(m->text_pc + 1u))
        {
            acorn_text_put(&m->text, m->text_char);
        }
    }
    if (tick.address >= 0xFC00u)
    {
        /* An access to a 1 MHz device holds the bus until the next 1 MHz
         * edge; the access itself happens on the last held cycle. */
        if (m->wait == 0u)
        {
            m->wait = (uint8_t)bbc_cycle_cost(tick.address, m->cycles);
        }
        if (m->wait > 1u)
        {
            m->wait--;
            if (hw != 0)
            {
                machine_tick(m, extras);
            }
            return;
        }
        m->wait = 0u;
    }
    is_fetch = qe6502_is_fetch(tick) != 0u ? 1 : 0;
    m->access_fetch = is_fetch;
    if (sync != 0)
    {
        update_irq(m, extras);
    }

    if (qe6502_is_jammed(tick) != 0u)
    {
        if (hw != 0)
        {
            m->cycles++;
        }
        return;
    }

    if (m->system_rom_active == 0 && is_fetch != 0 &&
        tick.address == 0xFFEEu)
    {
        bbc_stub_output_char(m, qe6502_get_a(&m->cpu));
        data = 0x60u;
    }
    else if (m->system_rom_active == 0 && is_fetch != 0 &&
             tick.address == 0xFFF4u)
    {
        bbc_stub_osbyte(m);
        data = 0x60u;
    }
    else if (qe6502_is_write(tick) != 0u)
    {
        data = tick.bus;
        mem_write(m, tick.address, data);
    }
    else
    {
        data = mem_read(m, tick.address);
    }

    if (is_fetch != 0)
    {
        if (tick.address == m->wrch_target)
        {
            m->text_pending = 1;
            m->text_char = qe6502_get_a(&m->cpu);
            m->text_pc = tick.address;
        }
        m->prev_fetch_hazel =
            tick.address >= 0xC000u && tick.address <= 0xDFFFu;
        m->prev_fetch_paged =
            tick.address >= 0xA000u && tick.address <= 0xAFFFu;
        if (m->acia_irq_line != 0)
        {
            uint16_t handler = (uint16_t)m->base[0x00FE] |
                               ((uint16_t)m->base[0x00FF] << 8);
            if (tick.address == handler && handler != 0xFFEEu)
            {
                m->acia_irq_line = 0;
            }
        }
    }

    m->tick = qe6502_tick(&m->cpu, data);
    m->access_fetch = 0;
    if (hw != 0)
    {
        machine_tick(m, extras);
    }
}

bbc_machine_t *bbc_machine_create(void)
{
    bbc_machine_t *m = (bbc_machine_t *)calloc(1, sizeof(*m));

    if (m == NULL)
    {
        return NULL;
    }
    user_port_reset(m);
    acorn_text_reset(&m->text);
    m->wrch_target = 0x10000u;
    tape_writer_init(&m->tape_wr);
    keyq_init(&m->keyq, m->keyq_ev, BBC_KEY_EVENTS, BBC_KEY_EVENTS - 1u);
    m->language_slot = 0;
    m->serial_cts = 1;
    m->cpu_ratio = 1;
    m->last_irq = -1;
    i8271_init(&m->fdc);
    wd1770_init(&m->wdc);
    bbc_adc_init(&m->adc);
    sn76489_reset(&m->sound);
    bbc_rtc_defaults(m);
    bbc_setup_system_stubs(m);
    return m;
}

void bbc_machine_destroy(bbc_machine_t *machine)
{
    if (machine != NULL)
    {
        tube_destroy(machine->tube);
        bus1m_destroy(machine->bus);
        acorn_debug_free(machine->dbg);
        for (int i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
        {
            bbc_carrier_destroy(machine->carrier[i]);
        }
        free(machine->aqr[0].store);
        free(machine->aqr[1].store);
        tape_src_close(machine->tape_src);
        tape_edges_free(&machine->tape_out);
        tape_writer_free(&machine->tape_wr);
    }
    free(machine);
}

void bbc_machine_set_stick(bbc_machine_t *machine, int port,
                           const joy_stick_t *stick)
{
    uint8_t bit = (uint8_t)(port == 0 ? 0x10u : 0x20u);

    if (port < 0 || port > 1)
    {
        return;
    }
    bbc_adc_set_stick(&machine->adc, port, stick);
    machine->fire_pb = (uint8_t)((stick->buttons & JOY_FIRE1) != 0u
                                     ? (machine->fire_pb | bit)
                                     : (machine->fire_pb & ~bit));
}

void bbc_machine_set_tube(bbc_machine_t *machine, tube_t *tube, int internal)
{
    if (machine->tube != tube)
    {
        tube_destroy(machine->tube);
    }
    machine->tube = tube;
    machine->tube_internal = (uint8_t)(internal != 0);
    machine->tube_due = BBC_TUBE_STEP;
    machine->tube_irq_gen = tube != NULL ? tube_ula_line_gen(&tube->ula) - 1u : 0u;
    if (tube != NULL)
    {
        tube_rebase(tube, machine->cycles);
    }
}

tube_t *bbc_machine_tube(const bbc_machine_t *machine)
{
    return machine->tube;
}

bus1m_t *bbc_machine_bus(const bbc_machine_t *machine)
{
    return machine->bus;
}

void bbc_machine_set_bus(bbc_machine_t *machine, bus1m_t *bus)
{
    if (machine->bus != bus)
    {
        bus1m_destroy(machine->bus);
    }
    machine->bus = bus;
}

void bbc_machine_set_model(bbc_machine_t *machine, bbc_model_t model)
{
    if (machine != NULL)
    {
        machine->model = model;
        machine->ram16 = 0;
        machine->xlatch = 0;
        machine->bx = 0;
    }
}

void bbc_machine_set_main_ram(bbc_machine_t *machine, bbc_xram_latch_t latch)
{
    if (machine == NULL)
    {
        return;
    }
    machine->xlatch = machine->model == BBC_MODEL_B ? (int)latch : 0;
    machine->xmode = 0;
    machine->bx = machine->ram16 != 0 || machine->xlatch != 0;
}

/* The Model B's 16K leaves A14 unconnected, so each half of &0000 to &7FFF
 * is the same RAM. The B+128 adds four sideways banks. */
void bbc_machine_set_ram_kb(bbc_machine_t *machine, int kb)
{
    static const int k_b128[4] = {0, 1, 12, 13};

    if (machine == NULL)
    {
        return;
    }
    machine->ram16 = machine->model == BBC_MODEL_B && kb == 16;
    machine->bx = machine->ram16 != 0 || machine->xlatch != 0;
    if (machine->model == BBC_MODEL_BPLUS && kb == 128)
    {
        for (int i = 0; i < 4; i++)
        {
            if (machine->slot_kind[k_b128[i]] == SLOT_ABSENT)
            {
                bbc_machine_set_slot_ram(machine, k_b128[i]);
            }
        }
    }
}

bbc_model_t bbc_machine_model(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->model : BBC_MODEL_MASTER128;
}

void bbc_machine_set_mode(bbc_machine_t *machine, const char *mode)
{
    size_t i;

    if (machine == NULL || mode == NULL)
    {
        return;
    }
    for (i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
    {
        if (machine->slot_kind[i] == SLOT_ROM)
        {
            size_t len = strlen(mode);
            if (len > 31u)
            {
                len = 31u;
            }
            memset(machine->slots[i] + 0x3F00, 0, 32);
            memcpy(machine->slots[i] + 0x3F00, mode, len);
        }
    }
}

static void tape_reset(bbc_machine_t *m)
{
    m->tape_time = 0;
    m->tape_last_edge = 0;
    m->tape_tone = 1;
    m->tape_high_run = 0;
    m->cas_rx_active = 0;
    m->cas_rx_pending = 0;
}

int bbc_machine_load_tape(bbc_machine_t *machine, const uint8_t *data,
                          size_t size, char *err, size_t errcap)
{
    tape_src_t *src = NULL;

    if (machine == NULL || data == NULL)
    {
        return -1;
    }
    /* An empty image is an ejected tape. */
    if (size != 0u)
    {
        src = tape_src_open(data, size, err, errcap);
        if (src == NULL)
        {
            return -1;
        }
    }
    bbc_machine_set_tape(machine, src);
    return 0;
}

void bbc_machine_set_tape(bbc_machine_t *machine, tape_src_t *src)
{
    tape_src_close(machine->tape_src);
    machine->tape_src = src;
    machine->tape_attached = src != NULL;
    tape_reset(machine);
}

const uint8_t *bbc_machine_tape_saved(const bbc_machine_t *machine,
                                      size_t *len)
{
    return tape_writer_chunks(&machine->tape_wr, len);
}

void bbc_machine_tape_saved_done(bbc_machine_t *machine)
{
    tape_writer_clear(&machine->tape_wr);
}

void bbc_machine_tape_rewind(bbc_machine_t *machine)
{
    tape_src_rewind(machine->tape_src);
    tape_reset(machine);
}

const tape_src_t *bbc_machine_tape(const bbc_machine_t *machine)
{
    return machine->tape_src;
}

static void start_cpu(bbc_machine_t *m)
{
    m->wait = 0u;
    uint16_t entry = 0x8100u;
    int slot = m->language_slot;

    if (m->system_rom_active != 0)
    {
        entry = (uint16_t)m->system_rom[0x3FFCu] |
                ((uint16_t)m->system_rom[0x3FFDu] << 8);
    }
    else if (valid_slot(slot) && m->slot_kind[slot] == SLOT_CARRIER &&
             bbc_carrier_peek(m->carrier[slot], 0u) == 0x4Cu)
    {
        entry = (uint16_t)bbc_carrier_peek(m->carrier[slot], 1u) |
                ((uint16_t)bbc_carrier_peek(m->carrier[slot], 2u) << 8);
    }
    else if (valid_slot(slot) && m->slot_kind[slot] != SLOT_ABSENT &&
             m->slot_kind[slot] != SLOT_CARRIER && m->slots[slot][0] == 0x4Cu)
    {
        entry = (uint16_t)m->slots[slot][1] |
                ((uint16_t)m->slots[slot][2] << 8);
    }
    m->cpu = qe6502_setup(m->model == BBC_MODEL_MASTER128
                              ? qe6502_model_65c12
                              : qe6502_model_nmos);
    (void)qe6502_restart(&m->cpu);
    qe6502_set_s(&m->cpu, 0xFFu);
    qe6502_set_p(&m->cpu, (uint8_t)(qe6502_flag_UN | qe6502_flag_I));
    m->cpu_active = 1;
    m->last_irq = -1;
    m->last_nmi = 0;
    m->prev_fetch_hazel = 0;
    m->prev_fetch_paged = 0;
    m->access_fetch = 0;
    m->tick = qe6502_goto(&m->cpu, entry);
}

void bbc_machine_reset(bbc_machine_t *machine, bbc_machine_reset_t kind)
{
    size_t i;

    if (machine == NULL)
    {
        return;
    }

    acorn_text_reset(&machine->text);
    machine->wrch_target = 0x10000u;
    machine->text_pending = 0;
    if (kind == BBC_MACHINE_RESET_COLD)
    {
        memset(machine->base, 0, sizeof(machine->base));
        memset(machine->base + 0x7C00u, 0x20, 1024u);
        if (machine->ram16 != 0)
        {
            /* The mirror of the screen's last page. */
            memset(machine->base + 0x3C00u, 0x20, 1024u);
        }
        memset(machine->xram, 0, sizeof(machine->xram));
        machine->xmode = 0;
        memset(machine->lynne, 0, sizeof(machine->lynne));
        memset(machine->lynne + 0x4C00u, 0x20, 1024u);
        memset(machine->andy, 0, sizeof(machine->andy));
        memset(machine->hazel, 0, sizeof(machine->hazel));
        for (i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
        {
            bbc_carrier_reset(machine->carrier[i]);
        }
        for (i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
        {
            if (bbc_slot_is_ram(machine->slot_kind[i]) &&
                (machine->slot_nv & (1u << i)) == 0u)
            {
                memset(machine->slots[i], 0, BBC_MACHINE_ROM_SIZE);
            }
        }
        for (i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
        {
            /* Lock registers do not survive power off; a switch does. */
            bbc_slot_lock(machine, (int)i,
                          (machine->lock_on & (1u << i)) != 0u);
        }
        if (machine->msd_bank != 0)
        {
            memcpy(machine->slots[machine->msd_bank - 1], machine->msd_image,
                   BBC_MACHINE_ROM_SIZE);
        }
        for (i = 0; i < 2; i++)
        {
            aqr_t *q = &machine->aqr[i];

            if (q->first != 0u)
            {
                q->reg = 0;
                if ((machine->slot_nv & (1u << (q->first - 1))) == 0u)
                {
                    memset(q->store, 0, AQR_SIZE);
                }
                aqr_load(q, machine->slots[q->first - 1]);
            }
        }
        machine->romsel = machine->system_rom_active != 0
                              ? 0x0Fu
                              : (uint8_t)(machine->language_slot & 0x0F);
        machine->acccon = 0;
        machine->ula = 0;
        memset(machine->via_latch, 0, sizeof(machine->via_latch));
        machine->rtc_ce = 0;
        machine->rtc_as = 0;
        machine->rtc_address = 0;
        memset(machine->crtc, 0, sizeof(machine->crtc));
        machine->crtc_address = 0;
        machine->video_ula_control = 0;
        memset(machine->video_ula_palette, 0,
               sizeof(machine->video_ula_palette));
        memset(machine->key_matrix, 0, sizeof(machine->key_matrix));
        keyq_init(&machine->keyq, machine->keyq_ev, BBC_KEY_EVENTS,
                  BBC_KEY_EVENTS - 1u);
        machine->key_next_cycle = 0;
        memset(machine->key_down_at, 0, sizeof(machine->key_down_at));
        machine->key_live_due = 0;
        machine->cassette_motor = 0;
        tape_writer_stop(&machine->tape_wr);
        memset(&machine->sysvia, 0, sizeof(machine->sysvia));
        memset(&machine->uservia, 0, sizeof(machine->uservia));
        machine->via_due = 0;
        bbc_adc_reset(&machine->adc);
        machine->acia_control = 0;
        machine->acia_status = 0;
        machine->acia_rx_data = 0;
        machine->acia_pending = 0;
        machine->acia_irq_line = 0;
        machine->acia_dcd_in = 0;
        machine->acia_dcd_latched = 0;
        machine->acia_status_read = 0;
        machine->printer_ack = 0;
        machine->printer_pending = 0;
        machine->printer_ack_pending = 0;
        machine->printer_len = 0;
        machine->printer_strobes = 0;
        if (machine->mmc_attached != 0)
        {
            sdcard_reset(&machine->mmc_card);
        }
        sd_spi_reset(&machine->msd);
        user_port_reset(machine);
        machine->cas_rx_active = 0;
        machine->cas_rx_pending = 0;
        machine->cas_tx_active = 0;
        machine->cas_tx_halves = 0;
        machine->tape_out_u = 0;
        machine->tape_out_next_u = 0;
        machine->serial_tx_len = 0;
        machine->serial_rx_head = 0;
        machine->serial_rx_tail = 0;
        machine->cycles = 0;
        i8271_clock_reset(&machine->fdc);
        wd1770_clock_reset(&machine->wdc);
        bbc_rtc_clock_start(&machine->rtc_clock, 0u);
        machine->rtc_irq = 0;
        machine->wait = 0;
        if (machine->bus != NULL)
        {
            bus1m_reset(machine->bus, 1);
        }
        if (machine->tube != NULL)
        {
            tube_reset(machine->tube);
            tube_rebase(machine->tube, 0);
        }
        sn76489_reset(&machine->sound);
        machine->sound_cycles = 0;
        machine->main_row = 0;
        machine->main_col = 0;
        machine->lynne_row = 0;
        machine->lynne_col = 0;
        bbc_setup_system_stubs(machine);
    }
    else
    {
        /* BREAK reaches the CPU and the disc controller, not the system VIA:
           the MOS reads its IER to tell a warm reset from power-on, and a
           power-on start wipes the RAM the sideways ROMs keep their workspace
           flags in. Pending flags, timers and the port latch therefore
           survive, as they do on the hardware. */
        memset(&machine->uservia, 0, sizeof(machine->uservia));
        machine->uservia.now = machine->cycles >> 1;
        machine->via_due = 0;
        adc_sync_cb1(machine);
        if (machine->mmc_attached != 0)
        {
            sdcard_abort(&machine->mmc_card);
        }
        user_port_reset(machine);
        machine->acia_control = 0;
        machine->acia_status = 0;
        machine->acia_pending = 0;
        machine->acia_irq_line = 0;
        machine->acia_dcd_in = 0;
        machine->acia_dcd_latched = 0;
        machine->acia_status_read = 0;
        machine->romsel = (uint8_t)(machine->language_slot & 0x0F);
        machine->acccon = 0;
        /* The reset line runs to the 1 MHz bus and the Tube: the host ROM
           waits for the second processor's banner after every BREAK. */
        if (machine->bus != NULL)
        {
            bus1m_reset(machine->bus, 0);
        }
        if (machine->tube != NULL)
        {
            tube_reset(machine->tube);
        }
    }
    i8271_reset(&machine->fdc);
    bbc_drive_control_write(machine, 0);
    video_reset(machine);
    start_cpu(machine);
    if (machine->dbg != NULL)
    {
        acorn_debug_on_reset(machine->dbg);
    }
}

static uint8_t debug_peek(void *user, uint16_t addr)
{
    return bbc_machine_peek_memory((const bbc_machine_t *)user, addr);
}

static void debug_context(const bbc_machine_t *m, uint16_t pc,
                          acorn_debug_ctx_t *c)
{
    c->pc = pc;
    c->a = qe6502_get_a(&m->cpu);
    c->x = qe6502_get_x(&m->cpu);
    c->y = qe6502_get_y(&m->cpu);
    c->s = qe6502_get_s(&m->cpu);
    c->p = qe6502_get_p(&m->cpu);
    c->rom_slot = m->romsel & 0x0F;
    c->user = (void *)m;
    c->peek = debug_peek;
}

/* The ordinary loop with the debugger's tests around each bus cycle. A stop
 * leaves m->tick at the fetch of the instruction it stopped before. */
/* A mouse needs its steps spread through the field, not one per call. */
#define AMX_SLICE_CYCLES 500u

static uint64_t debug_run(bbc_machine_t *m, uint64_t cycles,
                          acorn_stop_t *stop)
{
    acorn_debug_t *d = m != NULL ? m->dbg : NULL;
    acorn_debug_ctx_t ctx;
    uint64_t i = 0;

    if (stop != NULL)
    {
        stop->reason = ACORN_STOP_NONE;
    }
    if (d == NULL)
    {
        bbc_machine_run_cycles(m, cycles);
        return cycles;
    }
    for (; i < cycles; i++)
    {
        int stopped = 0;

        if (m->cpu_active != 0 && m->wait == 0u)
        {
            qe6502_tick_t tick = m->tick;

            if (qe6502_is_jammed(tick) != 0u)
            {
                debug_context(m, qe6502_get_pc(&m->cpu), &ctx);
                stopped = acorn_debug_at_jam(d, ctx.pc);
            }
            else if (qe6502_is_fetch(tick) != 0u)
            {
                d->last_fetch_pc = tick.address;
                if (acorn_debug_fetch_maybe(d, tick.address) != 0)
                {
                    debug_context(m, tick.address, &ctx);
                    stopped = acorn_debug_at_fetch(d, &ctx);
                }
                else if (acorn_debug_records(d) != 0)
                {
                    ctx.pc = tick.address;
                    ctx.rom_slot = m->romsel & 0x0F;
                    if (d->trace_on != 0)
                    {
                        debug_context(m, tick.address, &ctx);
                    }
                    acorn_debug_record_fetch(d, &ctx);
                }
            }
            else if (d->watching != 0)
            {
                if (qe6502_is_write(tick) != 0u)
                {
                    if (acorn_debug_write_maybe(d, tick.address) != 0)
                    {
                        debug_context(m, d->last_fetch_pc, &ctx);
                        acorn_debug_watch_hit(d, &ctx, tick.address, 1,
                                              tick.bus);
                    }
                }
                else if (acorn_debug_read_maybe(d, tick.address) != 0)
                {
                    debug_context(m, d->last_fetch_pc, &ctx);
                    acorn_debug_watch_hit(d, &ctx, tick.address, 0,
                                          bbc_machine_peek_memory(m, tick.address));
                }
            }
        }
        if (stopped != 0)
        {
            if (stop != NULL)
            {
                *stop = d->stop;
            }
            break;
        }
        step_cpu(m, m->tube != NULL, TICK_HARDWARE, IRQ_RESYNC);
    }
    bbc_sound_catch_up(m);
    return i;
}

uint64_t bbc_machine_run_debug(bbc_machine_t *m, uint64_t cycles,
                               acorn_stop_t *stop)
{
    uint64_t done = 0;

    if (m == NULL || m->amx_attached == 0)
    {
        return debug_run(m, cycles, stop);
    }
    while (done < cycles)
    {
        uint64_t want = cycles - done;
        uint64_t n = want < AMX_SLICE_CYCLES ? want : AMX_SLICE_CYCLES;
        uint64_t ran = debug_run(m, n, stop);

        done += ran;
        if (ran < n)
        {
            break;
        }
        bbc_amx_service(m);
    }
    return done;
}

/* The extra ticks of an overclocked cycle. A tick at &FC00 or above (1 MHz
 * bus, page &FE, vectors) ends the burst and is made on a hardware cycle, so
 * device registers and bus stretching stay at real time, and no extra tick
 * reaches a device, a stub or the wait state. Nothing here moves a device
 * line: the IRQ level was synced at the end of the hardware tick, and only an
 * ACIA latch cleared by a fetch at the handler changes it, which is synced at
 * once. With a Tube fitted its line is read on every tick. *
 * The CPU tick is called out of line: inlining qe6502_tick here as well
 * changed how the compiler laid out the ratio 1 run loops, costing them a
 * percent of an idle field. */
static inline __attribute__((always_inline)) void extra_ticks(
    bbc_machine_t *m, unsigned ratio, int extras, bbc_model_t model)
{
    qe6502_tick_t tick = m->tick;
    unsigned k;

    if (m->wait != 0u || m->cpu_active == 0)
    {
        return;
    }
    for (k = 1; k < ratio && tick.address < 0xFC00u; k++)
    {
        const int is_fetch = qe6502_is_fetch(tick) != 0u ? 1 : 0;
        uint8_t data;

        if (m->text_pending != 0)
        {
            m->text_pending = 0;
            if (tick.address == (uint16_t)(m->text_pc + 1u))
            {
                acorn_text_put(&m->text, m->text_char);
            }
        }
        if (model != BBC_MODEL_B)
        {
            m->access_fetch = is_fetch;
        }
        if (extras != 0)
        {
            update_irq(m, extras);
        }
        if (qe6502_is_jammed(tick) != 0u)
        {
            k = ratio;
            break;
        }
        if (qe6502_is_write(tick) != 0u)
        {
            data = tick.bus;
            mem_write_for(m, tick.address, data, model);
        }
        else
        {
            data = mem_read_for(m, tick.address, model);
        }
        if (is_fetch != 0)
        {
            if (tick.address == m->wrch_target)
            {
                m->text_pending = 1;
                m->text_char = qe6502_get_a(&m->cpu);
                m->text_pc = tick.address;
            }
            if (model != BBC_MODEL_B)
            {
                m->prev_fetch_hazel =
                    tick.address >= 0xC000u && tick.address <= 0xDFFFu;
                m->prev_fetch_paged =
                    tick.address >= 0xA000u && tick.address <= 0xAFFFu;
            }
            if (m->acia_irq_line != 0)
            {
                uint16_t handler = (uint16_t)m->base[0x00FE] |
                                   ((uint16_t)m->base[0x00FF] << 8);
                if (tick.address == handler && handler != 0xFFEEu)
                {
                    m->acia_irq_line = 0;
                    tick = qe6502_tick_exported(&m->cpu, data);
                    update_irq(m, extras);
                    continue;
                }
            }
        }
        tick = qe6502_tick_exported(&m->cpu, data);
    }
    m->access_fetch = 0;
    m->tick = tick;
    m->cpu_ticks += k - 1u;
}

/* The CPU runs ratio ticks per hardware cycle. */
#ifdef ACORN_OC_REFERENCE
static __attribute__((noinline)) void run_overclocked_reference(
    bbc_machine_t *m, uint64_t cycles)
{
    const unsigned ratio = m->cpu_ratio;
    const int extras = m->tube != NULL ? 1 : 0;
    uint64_t i;
    unsigned k;

    for (i = 0; i < cycles; i++)
    {
        step_cpu(m, extras, TICK_HARDWARE, IRQ_RESYNC);
        m->cpu_ticks++;
        for (k = 1; k < ratio; k++)
        {
            if (m->tick.address >= 0xFC00u || m->wait != 0u ||
                m->cpu_active == 0)
            {
                break;
            }
            step_cpu(m, extras, TICK_CPU_ONLY, IRQ_RESYNC);
            m->cpu_ticks++;
        }
    }
}
#endif

static __attribute__((noinline)) void run_overclocked(bbc_machine_t *m,
                                                      uint64_t cycles)
{
    const unsigned ratio = m->cpu_ratio;
    const int extras = m->tube != NULL ? 1 : 0;
    uint64_t i;

#ifdef ACORN_OC_REFERENCE
    if (acorn_oc_reference != 0)
    {
        run_overclocked_reference(m, cycles);
        return;
    }
#endif
    for (i = 0; i < cycles; i++)
    {
        step_cpu(m, extras, TICK_HARDWARE, IRQ_RESYNC);
        m->cpu_ticks++;
        switch (m->model)
        {
        case BBC_MODEL_B:
            extra_ticks(m, ratio, extras, BBC_MODEL_B);
            break;
        case BBC_MODEL_BPLUS:
            extra_ticks(m, ratio, extras, BBC_MODEL_BPLUS);
            break;
        default:
            extra_ticks(m, ratio, extras, BBC_MODEL_MASTER128);
            break;
        }
    }
}

void bbc_machine_set_overclock(bbc_machine_t *machine, unsigned ratio)
{
    if (machine != NULL)
    {
        machine->cpu_ratio = (uint8_t)(ratio < 2u ? 1u : ratio);
    }
}

uint64_t bbc_machine_cpu_ticks(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->cpu_ticks : 0u;
}

unsigned bbc_machine_overclock(const bbc_machine_t *machine)
{
    return machine != NULL && machine->cpu_ratio > 1u ? machine->cpu_ratio : 1u;
}

static void run_cycles_slice(bbc_machine_t *machine, uint64_t cycles)
{
    uint64_t i;

    if (machine == NULL)
    {
        return;
    }
    if (machine->dbg != NULL && acorn_debug_armed(machine->dbg))
    {
        debug_run(machine, cycles, NULL);
        return;
    }
    if (machine->cpu_ratio > 1u)
    {
        run_overclocked(machine, cycles);
    }
    else if (machine->tube != NULL)
    {
        update_irq(machine, 1);
        for (i = 0; i < cycles; i++)
        {
            step_cpu(machine, 1, TICK_HARDWARE, IRQ_AS_LEFT);
        }
    }
    else
    {
        update_irq(machine, 0);
        for (i = 0; i < cycles; i++)
        {
            step_cpu(machine, 0, TICK_HARDWARE, IRQ_AS_LEFT);
        }
    }
    bbc_sound_catch_up(machine);
}

void bbc_machine_run_cycles(bbc_machine_t *machine, uint64_t cycles)
{
    if (machine != NULL && machine->amx_attached != 0)
    {
        while (cycles > 0)
        {
            uint64_t n = cycles < AMX_SLICE_CYCLES ? cycles : AMX_SLICE_CYCLES;

            run_cycles_slice(machine, n);
            bbc_amx_service(machine);
            cycles -= n;
        }
        return;
    }
    run_cycles_slice(machine, cycles);
}

static int hw_via(acorn_hw_reg_t *out, int n, const char *g, const via6522_t *via, uint64_t now)
{
    /* The counters as of now, without moving the VIA or its wires. */
    via6522_t t = *via;
    const via6522_t *v = &t;

    t.wires = NULL;
    via6522_run_to(&t, now >> 1);
    n = acorn_hw_add(out, n, g, "orb", v->orb);
    n = acorn_hw_add(out, n, g, "ora", v->ora);
    n = acorn_hw_add(out, n, g, "ddrb", v->ddrb);
    n = acorn_hw_add(out, n, g, "ddra", v->ddra);
    n = acorn_hw_add(out, n, g, "t1", v->t1_counter);
    n = acorn_hw_add(out, n, g, "t1l", v->t1_latch);
    n = acorn_hw_add(out, n, g, "t2", v->t2_counter);
    n = acorn_hw_add(out, n, g, "sr", v->sr);
    n = acorn_hw_add(out, n, g, "acr", v->acr);
    n = acorn_hw_add(out, n, g, "pcr", v->pcr);
    n = acorn_hw_add(out, n, g, "ifr", v->ifr);
    return acorn_hw_add(out, n, g, "ier", v->ier);
}

int bbc_machine_hw_state(const bbc_machine_t *m, acorn_hw_reg_t *out)
{
    int n = 0;

    if (m == NULL)
    {
        return 0;
    }
    n = hw_via(out, n, "sysvia", &m->sysvia, m->cycles);
    n = hw_via(out, n, "uservia", &m->uservia, m->cycles);
    for (unsigned i = 0; i < 18; i++)
    {
        char name[4];

        n = acorn_hw_add(out, n, "crtc", acorn_hw_index(name, 'r', i), m->crtc[i]);
    }
    n = acorn_hw_add(out, n, "crtc", "addr", m->crtc_address);
    n = acorn_hw_add(out, n, "ula", "control", m->video_ula_control);
    for (unsigned i = 0; i < 16; i++)
    {
        char name[4];

        n = acorn_hw_add(out, n, "ula", acorn_hw_index(name, 'p', i), m->video_ula_palette[i]);
    }
    n = acorn_hw_add(out, n, "paging", "romsel", m->romsel);
    n = acorn_hw_add(out, n, "paging", "acccon", m->acccon);
    n = acorn_hw_add(out, n, "paging", "drive", m->drive_control);
    for (unsigned i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
    {
        char name[4];

        n = acorn_hw_add(out, n, "paging", acorn_hw_index(name, 's', i), m->slot_kind[i]);
        if (m->slot_kind[i] == SLOT_CARRIER)
        {
            n = acorn_hw_add(out, n, "paging", acorn_hw_index(name, 'c', i),
                             bbc_carrier_bank(m->carrier[i]));
        }
    }
    return n;
}

int bbc_machine_set_reg(bbc_machine_t *m, int reg, uint16_t value)
{
    if (m == NULL)
    {
        return -1;
    }
    switch (reg)
    {
    case ACORN_REG_A: qe6502_set_a(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_X: qe6502_set_x(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_Y: qe6502_set_y(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_S: qe6502_set_s(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_P: qe6502_set_p(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_PC:
        /* Restart the fetch at the new address. */
        m->tick = qe6502_goto(&m->cpu, value);
        m->wait = 0u;
        break;
    default: return -1;
    }
    return 0;
}

void bbc_machine_debug_context(const bbc_machine_t *m, acorn_debug_ctx_t *ctx)
{
    debug_context(m, m->tick.address, ctx);
}

acorn_debug_t *bbc_machine_debug_enable(bbc_machine_t *machine)
{
    if (machine != NULL && machine->dbg == NULL)
    {
        machine->dbg = (acorn_debug_t *)malloc(sizeof(*machine->dbg));
        if (machine->dbg != NULL)
        {
            acorn_debug_init(machine->dbg);
        }
    }
    return machine != NULL ? machine->dbg : NULL;
}

void bbc_machine_debug_disable(bbc_machine_t *machine)
{
    if (machine != NULL)
    {
        acorn_debug_free(machine->dbg);
        machine->dbg = NULL;
    }
}

acorn_debug_t *bbc_machine_debug(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->dbg : NULL;
}

void bbc_machine_run_field(bbc_machine_t *machine)
{
    bbc_machine_run_cycles(machine, BBC_MACHINE_FIELD_CYCLES);
}

uint64_t bbc_machine_cycles(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->cycles : 0;
}

void bbc_machine_set_user_port(bbc_machine_t *machine,
                               const bbc_user_port_t *device)
{
    if (machine == NULL)
    {
        return;
    }
    memset(&machine->user_dev, 0, sizeof(machine->user_dev));
    if (device != NULL)
    {
        machine->user_dev = *device;
    }
}

void bbc_machine_via_pin(bbc_machine_t *machine, bbc_via_pin_t pin, int high)
{
    int level = high != 0;

    if (machine == NULL)
    {
        return;
    }
    bbc_via_sync(machine, &machine->uservia);
    switch (pin)
    {
    case BBC_VIA_PIN_CB1:
        machine->user_cb1_pinned = 1;
        machine->uservia.cb1_ext = (uint8_t)level;
        via6522_wire_update(&machine->uservia);
        break;
    case BBC_VIA_PIN_CB2:
        via6522_set_cb2(&machine->uservia, level);
        break;
    case BBC_VIA_PIN_CA1:
        via6522_set_ca1(&machine->uservia, level);
        break;
    case BBC_VIA_PIN_CA2:
        via6522_set_ca2(&machine->uservia, level);
        break;
    case BBC_VIA_PIN_PB6:
        via6522_set_pb6(&machine->uservia, level);
        break;
    default:
        break;
    }
    bbc_via_settle(machine);
}

const uint64_t *bbc_machine_tape_output(const bbc_machine_t *machine,
                                       size_t *count, int *initial_level,
                                       uint64_t *duration_ticks)
{
    if (machine == NULL || machine->tape_out_recorded == 0)
    {
        *count = 0;
        *initial_level = 0;
        *duration_ticks = 0;
        return NULL;
    }
    *count = machine->tape_out.count;
    *initial_level = machine->tape_out_level0;
    *duration_ticks = machine->tape_out_u / 3u;
    return machine->tape_out.v;
}

int bbc_machine_cassette_motor(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->cassette_motor : 0;
}

int bbc_machine_set_teletext_font(bbc_machine_t *machine, const uint8_t *data,
                                  size_t size)
{
    if (machine == NULL || data == NULL ||
        size != BBC_VIDEO_TELETEXT_FONT_SIZE)
    {
        return -1;
    }
    memcpy(machine->teletext_font, data, size);
    machine->have_teletext_font = 1;
    return 0;
}

void bbc_machine_render(const bbc_machine_t *machine, bbc_frame_t *frame)
{
    bbc_video_state_t state;
    const bbc_vidlog_t *log;
    int shadow;

    if (machine == NULL || frame == NULL)
    {
        return;
    }
    shadow = display_shadow(machine);
    state.crtc = machine->crtc;
    state.ula_control = machine->video_ula_control;
    state.ula_palette = machine->video_ula_palette;
    state.screen_size_bits = (uint8_t)(machine->via_latch[4] |
                                       (machine->via_latch[5] << 1));
    state.ram_low = machine->base;
    state.ram_shadow = machine->lynne - 0x3000;
    state.ram_high = shadow ? state.ram_shadow : machine->base;
    state.teletext_font =
        machine->have_teletext_font ? machine->teletext_font : NULL;
    state.field = machine->fields;
    /* A frame whose registers changed is drawn from its log; the frame just
     * finished is the one the log holds. */
    log = &machine->vlog[machine->vlog_cur ^ 1u];
    if (log->exact != 0u)
    {
        /* The bytes the picture started with, as its registers are. */
        state.ram_low = log->ram;
        state.ram_shadow = log->shadow_ram - 0x3000;
        state.ram_high = shadow ? state.ram_shadow : state.ram_low;
    }
    if (log->count != 0u && bbc_video_render_log_cached(log, &state, frame) != 0)
    {
        return;
    }
    if (log->exact != 0u)
    {
        /* No change, or a log that cannot be replayed: the registers the
         * picture started with are the whole truth for it, not the ones
         * written since. */
        state.crtc = log->crtc;
        state.ula_control = log->ula_control;
        state.ula_palette = log->palette;
        state.screen_size_bits = (uint8_t)(log->latch[0] | (log->latch[1] << 1));
        state.ram_high = log->shadow != 0u ? state.ram_shadow : state.ram_low;
    }
    bbc_video_render_cached(&state, frame);
}

uint32_t bbc_machine_field_count(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->fields : 0u;
}

/* The array behind a memory space, or NULL; *size is its length. */
static uint8_t *bbc_space_array(const bbc_machine_t *m, acorn_space_t space,
                                int bank, size_t *size, int *rom)
{
    int plus = m->model == BBC_MODEL_BPLUS || m->model == BBC_MODEL_MASTER128;

    *rom = 0;
    switch (space)
    {
    case ACORN_SPACE_RAM:
        *size = sizeof(m->base);
        return bank == 0 ? (uint8_t *)m->base : NULL;
    case ACORN_SPACE_SHADOW:
        *size = sizeof(m->lynne);
        return plus && bank == 0 ? (uint8_t *)m->lynne : NULL;
    case ACORN_SPACE_ANDY:
        *size = sizeof(m->andy);
        return plus && bank == 0 ? (uint8_t *)m->andy : NULL;
    case ACORN_SPACE_HAZEL:
        *size = sizeof(m->hazel);
        return plus && bank == 0 ? (uint8_t *)m->hazel : NULL;
    case ACORN_SPACE_ROM:
        *size = BBC_MACHINE_ROM_SIZE;
        if (bank < 0 || bank >= BBC_MACHINE_SLOT_COUNT ||
            m->slot_kind[bank] == SLOT_ABSENT)
        {
            return NULL;
        }
        *rom = m->slot_kind[bank] == SLOT_ROM ||
               m->slot_kind[bank] == SLOT_CARRIER;
        return m->slot_kind[bank] == SLOT_CARRIER
                   ? (uint8_t *)bbc_carrier_view(m->carrier[bank])
                   : (uint8_t *)m->slots[bank];
    case ACORN_SPACE_MOS:
        *size = BBC_MACHINE_ROM_SIZE;
        *rom = 1;
        return bank == 0 ? (uint8_t *)m->system_rom : NULL;
    default:
        return NULL;
    }
}

int bbc_machine_peek(const bbc_machine_t *m, acorn_space_t space, int bank,
                     uint32_t addr, uint8_t *out, size_t len)
{
    size_t size;
    int rom;
    const uint8_t *array;

    if (m == NULL || out == NULL)
    {
        return -1;
    }
    if (space == ACORN_SPACE_CPU)
    {
        if (bank != 0 || (size_t)addr + len > 0x10000u)
        {
            return -1;
        }
        for (size_t i = 0; i < len; i++)
        {
            out[i] = bbc_machine_peek_memory(m, (uint16_t)(addr + i));
        }
        return 0;
    }
    if (space == ACORN_SPACE_IO)
    {
        if (bank != 0 || addr < 0xFC00u || (size_t)addr + len > 0xFF00u)
        {
            return -1;
        }
        for (size_t i = 0; i < len; i++)
        {
            uint16_t a = (uint16_t)(addr + i);

            out[i] = a >= 0xFE00u ? bbc_peek_io(m, a)
                                  : bbc_machine_peek_memory(m, a);
        }
        return 0;
    }
    array = bbc_space_array(m, space, bank, &size, &rom);
    if (array == NULL || (size_t)addr + len > size)
    {
        return -1;
    }
    memcpy(out, array + addr, len);
    return 0;
}

int bbc_machine_poke(bbc_machine_t *m, acorn_space_t space, int bank,
                     uint32_t addr, const uint8_t *in, size_t len)
{
    size_t size;
    int rom;
    uint8_t *array;

    if (m == NULL || in == NULL)
    {
        return -1;
    }
    if (space == ACORN_SPACE_CPU)
    {
        if (bank != 0 || (size_t)addr + len > 0x10000u)
        {
            return -1;
        }
        for (size_t i = 0; i < len; i++)
        {
            mem_write(m, (uint16_t)(addr + i), in[i]);
        }
        return 0;
    }
    array = bbc_space_array(m, space, bank, &size, &rom);
    if (array == NULL || rom != 0 || (size_t)addr + len > size)
    {
        return -1;
    }
    memcpy(array + addr, in, len);
    return 0;
}

uint16_t bbc_machine_pc(const bbc_machine_t *machine)
{
    return machine != NULL ? qe6502_get_pc(&machine->cpu) : 0;
}

unsigned bbc_machine_fdc_unhandled(const bbc_machine_t *machine, uint8_t *last)
{
    if (machine == NULL)
    {
        return 0;
    }
    if (last != NULL)
    {
        *last = machine->fdc.unhandled_cmd;
    }
    return machine->fdc.unhandled;
}

int bbc_machine_jammed(const bbc_machine_t *machine)
{
    return machine != NULL && qe6502_is_jammed(machine->tick) != 0u;
}

uint8_t bbc_machine_s(const bbc_machine_t *machine)
{
    return machine != NULL ? qe6502_get_s(&machine->cpu) : 0;
}

uint8_t bbc_machine_peek_memory(const bbc_machine_t *machine, uint16_t addr)
{
    uint8_t acccon;

    if (machine == NULL)
    {
        return 0;
    }
    /* Only the Master's ACCCON bits change the map seen by user code. */
    acccon = machine->model == BBC_MODEL_MASTER128 ? machine->acccon : 0u;
    if (machine->xmode != 0 && addr < 0x8000u &&
        (addr >= 0x3000u || machine->xmode == 2))
    {
        return machine->xram[addr];
    }
    if (addr >= 0xFF00u)
    {
        return machine->system_rom_active != 0
                   ? machine->system_rom[addr - 0xC000u]
                   : machine->stub[addr - 0xFF00u];
    }
    if ((acccon & 0x40u) != 0u && addr >= 0xFC00u && addr <= 0xFEFFu)
    {
        return machine->system_rom_active != 0
                   ? machine->system_rom[addr - 0xC000u]
                   : 0;
    }
    if (addr >= 0xFE00u)
    {
        return bbc_peek_io(machine, addr);
    }
    if (addr >= 0xE000u && addr <= 0xFBFFu)
    {
        return machine->system_rom_active != 0
                   ? machine->system_rom[addr - 0xC000u]
                   : 0;
    }
    if (addr >= 0xFC00u && addr <= 0xFDFFu)
    {
        if ((acccon & 0x20u) == 0u && machine->bus != NULL)
        {
            uint8_t v;

            if (bus1m_read(machine->bus, addr, machine->cycles, 0, &v))
            {
                return v;
            }
        }
        if ((acccon & 0x20u) != 0u && machine->msd_fitted != 0 &&
            (addr == 0xFC80u || addr == 0xFC81u))
        {
            sd_spi_t *s = (sd_spi_t *)&machine->msd;

            return addr == 0xFC80u ? sd_spi_read_data(s, machine->cycles, 0)
                                   : sd_spi_read_status(s, machine->cycles, 0);
        }
        return 0xFFu;
    }
    if (addr >= 0xC000u && addr <= 0xDFFFu)
    {
        if ((acccon & 0x08u) != 0u)
        {
            return machine->hazel[addr - 0xC000u];
        }
        return machine->system_rom_active != 0
                   ? machine->system_rom[addr - 0xC000u]
                   : 0;
    }
    if (addr >= 0x8000u && addr <= 0xBFFFu)
    {
        if (addr <= 0x8FFFu && (machine->romsel & 0x80u) != 0u)
        {
            return machine->andy[addr - 0x8000u];
        }
        if (addr <= 0xAFFFu && (machine->romsel & 0x80u) != 0u &&
            machine->model == BBC_MODEL_BPLUS)
        {
            return machine->hazel[addr - 0x9000u];
        }
        {
            int slot = machine->romsel & 0x0Fu;
            return bbc_slot_peek(machine, slot, (uint16_t)(addr - 0x8000u));
        }
    }
    if (addr >= 0x3000u && addr <= 0x7FFFu)
    {
        if ((acccon & 0x04u) != 0u ||
            ((acccon & 0x02u) != 0u &&
             machine->prev_fetch_hazel != 0))
        {
            return machine->lynne[addr - 0x3000u];
        }
        return machine->base[addr];
    }
    if (addr >= 0x8000u)
    {
        return 0;
    }
    return machine->base[addr];
}

void bbc_machine_status(const bbc_machine_t *m, acorn_status_t *out)
{
    memset(out, 0, sizeof *out);
    if (m == NULL)
    {
        return;
    }
    /* Addressable latch bits 6 and 7 drive the LEDs, active low. */
    out->has = ACORN_STATUS_HAS_CAPS | ACORN_STATUS_HAS_SHIFT |
               ACORN_STATUS_HAS_TAPE | ACORN_STATUS_HAS_JOY;
    out->caps = m->via_latch[6] == 0u;
    out->shift = m->via_latch[7] == 0u;
    out->tape_motor = m->cassette_motor != 0;
    out->tape_pos_x10 = ACORN_STATUS_TAPE_NONE;
    if (m->tape_src != NULL && tape_src_length(m->tape_src) != 0u)
    {
        out->tape_pos_x10 = (uint16_t)((tape_src_position(m->tape_src) * 1000u) /
                                       tape_src_length(m->tape_src));
    }
    if (m->model == BBC_MODEL_B)
    {
        for (int d = 0; d < I8271_DRIVES; d++)
        {
            const i8271_drive_t *dr = &m->fdc.drive[d];

            out->has |= ACORN_STATUS_HAS_DRIVE0 << d;
            out->drive[d].loaded = dr->data != NULL;
            out->drive[d].track = (uint8_t)dr->head;
            out->drive[d].motor = m->fdc.phase != 0 && m->fdc.unit == d;
            out->drive[d].io_count = m->fdc.io_count[d];
            out->drive[d].io_write = m->fdc.io_write[d];
        }
    }
    else
    {
        for (int d = 0; d < WD1770_DRIVES; d++)
        {
            const wd1770_drive_t *dr = &m->wdc.drive[d];

            out->has |= ACORN_STATUS_HAS_DRIVE0 << d;
            out->drive[d].loaded = dr->data != NULL;
            out->drive[d].track = (uint8_t)dr->head;
            out->drive[d].side = (uint8_t)(m->wdc.side != 0);
            out->drive[d].motor = m->wdc.motor != 0 && m->wdc.unit == d;
            out->drive[d].io_count = m->wdc.io_count[d];
            out->drive[d].io_write = m->wdc.io_write[d];
        }
    }
    if (m->mmc_attached != 0)
    {
        out->has |= ACORN_STATUS_HAS_MMC;
        out->mmc_loaded = 1;
        out->mmc_io_count = m->mmc_card.io_count;
        out->mmc_write = m->mmc_card.io_write;
    }
}
