#include "bbc_machine.h"
#include "i8271.h"
#include "mmc_volume.h"
#include "sdcard.h"
#include "sn76489.h"
#include "wd1770.h"

#include <qe6502/qe6502.h>

#include <stdlib.h>
#include <string.h>

#define BASE_RAM_SIZE 0x8000u
#define LYNNE_SIZE 0x5000u
#define ANDY_SIZE 0x1000u
#define HAZEL_SIZE 0x2000u
#define STUB_SIZE 0x100u
#define SERIAL_TX_MAX 1024u
#define PRINTER_MAX 512u

enum
{
    SLOT_ABSENT = 0,
    SLOT_ROM = 1,
    SLOT_RAM = 2
};

typedef struct
{
    uint64_t due;
    uint8_t ikn;
    uint8_t down;
} bbc_key_event_t;

typedef struct
{
    uint8_t orb;
    uint8_t ora;
    uint8_t ddrb;
    uint8_t ddra;
    uint8_t acr;
    uint8_t pcr;
    uint8_t ifr;
    uint8_t ier;
    uint16_t t1_latch;
    uint16_t t1_counter;
    int t1_running;
    uint16_t t2_latch;
    uint16_t t2_counter;
    int t2_running;
    /* Shift register: bits left in the current group, VIA cycles to the next
     * clock edge and per half clock, and the levels the VIA drives on CB1
     * and CB2 and sees from outside. clk_seen is the last CB1 wire level. */
    uint8_t sr;
    uint8_t sr_count;
    uint8_t sr_run;
    uint16_t sr_div;
    uint16_t sr_half;
    uint8_t cb1_out;
    uint8_t cb2_out;
    uint8_t cb1_ext;
    uint8_t cb2_ext;
    uint8_t clk_seen;
} via_t;

struct bbc_machine
{
    bbc_model_t model;
    uint8_t base[BASE_RAM_SIZE];
    uint8_t lynne[LYNNE_SIZE];
    uint8_t andy[ANDY_SIZE];
    uint8_t hazel[HAZEL_SIZE];
    uint8_t slots[BBC_MACHINE_SLOT_COUNT][BBC_MACHINE_ROM_SIZE];
    uint8_t slot_kind[BBC_MACHINE_SLOT_COUNT];
    uint8_t stub[STUB_SIZE];

    int language_slot;
    uint8_t romsel;
    uint8_t acccon;
    uint8_t ula;
    uint8_t acia_control;
    uint8_t acia_status;
    uint8_t acia_rx_data;
    uint8_t acia_pending_byte;
    int acia_pending;
    int acia_irq_line;
    /* DCD: the input level, the latched status bit and the first half of
     * the status-then-data read that clears it. */
    int acia_dcd_in;
    int acia_dcd_latched;
    int acia_status_read;
    int serial_rts;
    int serial_cts;
    int serial_dcd;
    int serial_break;
    int last_irq;

    int printer_ack;
    int printer_pending;
    int printer_ack_pending;
    uint64_t printer_ack_due;
    uint8_t printer_bytes[PRINTER_MAX];
    size_t printer_len;
    size_t printer_strobes;

    via_t sysvia;
    via_t uservia;
    bbc_user_port_t user_dev;
    int mmc_attached;
    mmc_volume_t mmc_vol;
    sdcard_t mmc_card;
    uint8_t user_seen_pb;
    uint8_t user_seen_clk;
    uint8_t user_seen_cb2;
    int user_in_notify;
    int user_cb1_pinned; /* something drives the clock wire */
    int user_ca1;
    int user_ca2;

    int tape_attached;
    int cassette_motor;
    /* Tape in: edge ticks (16 MHz) from the capture, played while the motor
     * runs with cassette selected. */
    uint64_t *tape_edges;
    size_t tape_edge_count;
    size_t tape_next;
    uint64_t tape_time;
    uint64_t tape_last_edge;
    int tape_tone;
    unsigned tape_high_run;
    /* Receiver framing the tones into bytes, 8 data bits LSB first. */
    int cas_rx_active;
    unsigned cas_rx_bit;
    unsigned cas_rx_shift;
    uint64_t cas_rx_start;
    int cas_rx_pending;
    uint8_t cas_rx_byte;
    int cas_rx_framing;
    uint64_t cas_rx_due;
    /* Tape out: the transmit shifter drives the serial ULA tone generator
     * (2400 Hz for 1, 1200 Hz for 0, high tone when idle). Edges are kept
     * from the last motor-on, timed in thirds of a 16 MHz tick. */
    int cas_tx_active;
    unsigned cas_tx_frame;
    unsigned cas_tx_bits;
    unsigned cas_tx_halves;
    int cas_tx_bit;
    int tape_out_level;
    int tape_out_level0;
    uint64_t tape_out_u;
    uint64_t tape_out_next_u;
    uint64_t *tape_out_edges;
    size_t tape_out_count;
    size_t tape_out_cap;
    int tape_out_recorded;

    uint8_t serial_tx[SERIAL_TX_MAX];
    size_t serial_tx_len;
    uint8_t serial_rx_queue[512];
    size_t serial_rx_head;
    size_t serial_rx_tail;
    uint64_t serial_rx_due;

    uint8_t system_rom[BASE_RAM_SIZE];
    int system_rom_active;
    int system_rom_partial;

    uint8_t rtc[BBC_MACHINE_CMOS_SIZE];
    uint8_t rtc_address;
    uint8_t via_latch[8];
    int rtc_ce;
    int rtc_as;

    uint8_t crtc_address;
    uint8_t crtc[32];
    uint8_t video_ula_control;
    uint8_t video_ula_palette[16];
    uint8_t teletext_font[BBC_VIDEO_TELETEXT_FONT_SIZE];
    int have_teletext_font;
    uint32_t fields;

    uint8_t key_matrix[8][16];
    bbc_key_event_t key_events[4096];
    size_t key_head;
    size_t key_tail;
    uint64_t key_next_cycle;
    /* Live key presses: when each key went down, and the latest event. */
    uint64_t key_down_at[128];
    uint64_t key_live_due;

    i8271_t fdc;
    wd1770_t wdc;
    uint8_t drive_control;
    sn76489_t sound;
    uint64_t sound_cycles;
    int last_nmi;

    qe6502_t cpu;
    qe6502_tick_t tick;
    int cpu_active;
    int access_fetch;
    int prev_fetch_hazel;
    int prev_fetch_paged;
    uint64_t cycles;
    int main_row;
    int main_col;
    int lynne_row;
    int lynne_col;
};

static void screen_scroll_if_needed(uint8_t *screen, int *row)
{
    if (*row < BBC_MACHINE_TEXT_ROWS)
    {
        return;
    }
    memmove(screen, screen + BBC_MACHINE_TEXT_COLS,
            (BBC_MACHINE_TEXT_ROWS - 1) * BBC_MACHINE_TEXT_COLS);
    memset(screen + (BBC_MACHINE_TEXT_ROWS - 1) * BBC_MACHINE_TEXT_COLS,
           0x20, BBC_MACHINE_TEXT_COLS);
    *row = BBC_MACHINE_TEXT_ROWS - 1;
}

/* The screen is in shadow RAM: ACCCON bit 0 on the Master, &FE34 bit 7 on
 * the B+. */
static int display_shadow(const bbc_machine_t *m)
{
    if (m->model == BBC_MODEL_MASTER128)
    {
        return (m->acccon & 0x01u) != 0u;
    }
    return m->model == BBC_MODEL_BPLUS && (m->acccon & 0x80u) != 0u;
}

static void output_char(bbc_machine_t *m, uint8_t c)
{
    uint8_t ch = (uint8_t)(c & 0x7Fu);
    uint8_t *screen;
    int *row;
    int *col;

    if (display_shadow(m))
    {
        screen = m->lynne + 0x4C00u;
        row = &m->lynne_row;
        col = &m->lynne_col;
    }
    else
    {
        screen = m->base + 0x7C00u;
        row = &m->main_row;
        col = &m->main_col;
    }

    if (ch == 13u)
    {
        *col = 0;
        (*row)++;
        screen_scroll_if_needed(screen, row);
        return;
    }
    if (ch < 32u)
    {
        return;
    }
    screen[(*row) * BBC_MACHINE_TEXT_COLS + *col] = ch;
    (*col)++;
    if (*col >= BBC_MACHINE_TEXT_COLS)
    {
        *col = 0;
        (*row)++;
        screen_scroll_if_needed(screen, row);
    }
}

static void setup_system_stubs(bbc_machine_t *m)
{
    memset(m->stub, 0, sizeof(m->stub));
    m->stub[0x00] = 0x6Cu;
    m->stub[0x01] = 0xFEu;
    m->stub[0x02] = 0x00u;
    m->stub[0xEE] = 0x60u;
    m->stub[0xF4] = 0x60u;
    m->stub[0xFE] = 0x00u;
    m->stub[0xFF] = 0xFFu;
}

static int valid_slot(int slot)
{
    return slot >= 0 && slot < BBC_MACHINE_SLOT_COUNT;
}

static uint8_t via_t1_low(const via_t *v)
{
    return (uint8_t)(v->t1_counter & 0xFFu);
}

static uint8_t via_t1_high(const via_t *v)
{
    return (uint8_t)(v->t1_counter >> 8);
}

static int key_is_down(const bbc_machine_t *m, int ikn)
{
    int row = (ikn >> 4) & 7;
    int col = ikn & 15;

    return m->key_matrix[row][col] != 0u;
}

static int key_any_in_column(const bbc_machine_t *m, int col)
{
    int row;

    for (row = 1; row < 8; row++)
    {
        if (m->key_matrix[row][col & 15] != 0u)
        {
            return 1;
        }
    }
    return 0;
}

static int key_any_down(const bbc_machine_t *m)
{
    int col;

    for (col = 0; col < 16; col++)
    {
        if (key_any_in_column(m, col) != 0)
        {
            return 1;
        }
    }
    return 0;
}

static uint8_t rtc_read_reg(bbc_machine_t *m)
{
    uint8_t addr = (uint8_t)(m->rtc_address & 0x3Fu);

    if (addr == 0x0Cu)
    {
        uint8_t value = m->rtc[0x0Cu];
        m->rtc[0x0Cu] = 0;
        return value;
    }
    if (addr == 0x0Du)
    {
        return (uint8_t)(m->rtc[0x0Du] | 0x80u);
    }
    if (addr == 0x0Au)
    {
        return (uint8_t)(m->rtc[0x0Au] & (uint8_t)~0x80u);
    }
    return m->rtc[addr];
}

static void rtc_write_reg(bbc_machine_t *m, uint8_t value)
{
    uint8_t addr = (uint8_t)(m->rtc_address & 0x3Fu);

    if (addr == 0x0Cu || addr == 0x0Du)
    {
        return;
    }
    m->rtc[addr] = value;
}

static uint8_t system_slow_read(bbc_machine_t *m, const via_t *v)
{
    if (m->rtc_ce != 0 && m->via_latch[2] != 0u &&
        m->via_latch[1] != 0u)
    {
        return rtc_read_reg(m);
    }
    if (m->via_latch[3] == 0u)
    {
        int ikn = (int)(v->ora & 0x7Fu);
        return (uint8_t)((v->ora & 0x7Fu) |
                         (key_is_down(m, ikn) ? 0x80u : 0u));
    }
    if (m->rtc_ce != 0 && m->via_latch[2] != 0u)
    {
        return (uint8_t)(v->ora | 0x80u);
    }
    return v->ora;
}

/* Run the sound chip up to the current cycle; it ticks every 8 cycles. */
static void sound_catch_up(bbc_machine_t *m)
{
    uint64_t ticks = (m->cycles - m->sound_cycles) / 8u;

    if (ticks != 0u)
    {
        m->sound_cycles += ticks * 8u;
        sn76489_run(&m->sound, (uint32_t)ticks);
    }
}

/* The SN76489 takes the slow data bus while latch bit 0 holds its write
 * enable low. */
static void sound_bus_write(bbc_machine_t *m, const via_t *v)
{
    sound_catch_up(m);
    sn76489_write(&m->sound,
                  (uint8_t)((v->ora & v->ddra) | (uint8_t)~v->ddra));
}

static void system_via_port_b_write(bbc_machine_t *m, via_t *v,
                                    uint8_t value)
{
    int idx = value & 7;
    int ce = (value & 0x40u) != 0u ? 1 : 0;
    int as = (value & 0x80u) != 0u ? 1 : 0;
    uint8_t was = m->via_latch[idx];

    v->orb = value;
    m->via_latch[idx] = (uint8_t)((value >> 3) & 1u);
    if (idx == 0 && was != 0u && m->via_latch[0] == 0u)
    {
        sound_bus_write(m, v);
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

static int via_sr_mode(const via_t *v)
{
    return (v->acr >> 2) & 7;
}

/* CB1 is an output while the shift register runs on an internal clock. */
static int via_cb1_driven(const via_t *v)
{
    int mode = via_sr_mode(v);

    return mode == 1 || mode == 2 || (mode >= 4 && mode <= 6);
}

/* The clock wire joins CB1 and, on the user VIA, PB1. */
static int via_cb1_level(const bbc_machine_t *m, const via_t *v)
{
    if (via_cb1_driven(v) != 0)
    {
        return v->cb1_out;
    }
    if (v == &m->uservia && (v->ddrb & 0x02u) != 0u)
    {
        return (v->orb >> 1) & 1;
    }
    return v->cb1_ext;
}

static int via_cb2_level(const via_t *v)
{
    return via_sr_mode(v) >= 4 ? v->cb2_out : v->cb2_ext;
}

/* Take the levels now on the wires as the ones already seen, so that the
 * edge trackers do not report a change that never happened. */
static void user_port_sync(bbc_machine_t *m)
{
    const via_t *v = &m->uservia;

    m->user_seen_pb = (uint8_t)((v->orb & v->ddrb) | (uint8_t)~v->ddrb);
    m->user_seen_clk = (uint8_t)via_cb1_level(m, v);
    m->user_seen_cb2 = (uint8_t)via_cb2_level(v);
    m->uservia.clk_seen = m->user_seen_clk;
}

/* Nothing drives the clock line while both ends are inputs; a card socket
 * holds it high. */
static void user_port_reset(bbc_machine_t *m)
{
    m->user_in_notify = 0;
    m->user_cb1_pinned = m->mmc_attached != 0;
    m->uservia.cb1_ext = (uint8_t)(m->mmc_attached != 0);
    if (m->mmc_attached != 0)
    {
        m->uservia.cb2_ext = (uint8_t)sdcard_miso(&m->mmc_card);
    }
    user_port_sync(m);
}

static void user_port_notify(bbc_machine_t *m)
{
    const via_t *v = &m->uservia;
    uint8_t pb = (uint8_t)((v->orb & v->ddrb) | (uint8_t)~v->ddrb);
    uint8_t clk = (uint8_t)via_cb1_level(m, v);
    uint8_t cb2 = (uint8_t)via_cb2_level(v);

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

static void via_sr_in(via_t *v, int bit)
{
    v->sr = (uint8_t)((v->sr << 1) | (bit != 0 ? 1u : 0u));
}

static void via_sr_out(via_t *v)
{
    v->cb2_out = (uint8_t)(v->sr >> 7);
    v->sr = (uint8_t)((v->sr << 1) | v->cb2_out);
}

/* One bit done; after the eighth the flag is set and the clock stops,
 * except in free-run mode. */
static void via_sr_bit_done(via_t *v)
{
    if (v->sr_count == 0u)
    {
        return;
    }
    v->sr_count--;
    if (v->sr_count == 0u)
    {
        v->ifr |= 0x04u;
        if (via_sr_mode(v) == 4)
        {
            v->sr_count = 8u;
        }
        else
        {
            v->sr_run = 0;
        }
    }
}

/* Called whenever a level feeding the wires may have changed. A change of
 * the CB1 wire flags the CB1 interrupt when an outside source moved it and
 * clocks the shift register in the external-clock modes. */
static void via_wire_update(bbc_machine_t *m, via_t *v)
{
    int is_user = v == &m->uservia;
    uint8_t clk = (uint8_t)via_cb1_level(m, v);
    uint8_t old = v->clk_seen;
    int rising;
    int mode;

    if (is_user != 0)
    {
        user_port_notify(m);
    }
    if (clk == old)
    {
        return;
    }
    v->clk_seen = clk;
    rising = clk != 0u;
    if (via_cb1_driven(v) == 0)
    {
        int positive = (v->pcr & 0x10u) != 0u;

        if (rising == positive)
        {
            v->ifr |= 0x10u;
        }
    }
    mode = via_sr_mode(v);
    if (mode == 0 && rising)
    {
        via_sr_in(v, via_cb2_level(v));
    }
    else if (mode == 3 && rising && v->sr_count != 0u)
    {
        via_sr_in(v, via_cb2_level(v));
        via_sr_bit_done(v);
    }
    else if (mode == 7 && !rising && v->sr_count != 0u)
    {
        via_sr_out(v);
        via_sr_bit_done(v);
    }
    if (is_user != 0)
    {
        user_port_notify(m);
    }
}

/* A read or write of SR starts a group of eight shifts. */
static void via_sr_start(via_t *v)
{
    int mode = via_sr_mode(v);

    v->ifr &= (uint8_t)~0x04u;
    if (mode == 0)
    {
        return;
    }
    if (mode == 4 && v->sr_run != 0u)
    {
        return;
    }
    v->sr_count = 8u;
    if (via_cb1_driven(v) != 0)
    {
        v->sr_run = 1u;
        v->sr_half = (mode == 2 || mode == 6)
                         ? 1u
                         : (uint16_t)((v->t2_latch & 0xFFu) + 2u);
        v->sr_div = 1u;
    }
}

/* One VIA cycle of the internally clocked shift register. */
static void via_sr_tick(bbc_machine_t *m, via_t *v)
{
    int mode;

    if (v->sr_run == 0u || --v->sr_div != 0u)
    {
        return;
    }
    v->sr_div = v->sr_half;
    mode = via_sr_mode(v);
    if (v->cb1_out != 0u)
    {
        v->cb1_out = 0;
        if (mode >= 4)
        {
            via_sr_out(v);
        }
        via_wire_update(m, v);
    }
    else
    {
        v->cb1_out = 1u;
        via_wire_update(m, v);
        if (mode < 4)
        {
            via_sr_in(v, via_cb2_level(v));
        }
        via_sr_bit_done(v);
    }
}

/* IRB: driven pins read their latch, the others the outside level. The
 * clock wire shows on PB1. */
static uint8_t user_port_b_read(const bbc_machine_t *m, const via_t *v)
{
    uint8_t pins = 0xFFu;
    uint8_t clk;

    if (m->user_dev.port_b_in != NULL)
    {
        pins = m->user_dev.port_b_in(m->user_dev.ctx);
    }
    /* An open clock wire reads high. */
    clk = m->user_cb1_pinned != 0 || via_cb1_driven(v) != 0 ||
                  (v->ddrb & 0x02u) != 0u
              ? (uint8_t)via_cb1_level(m, v)
              : 1u;
    pins = (uint8_t)((pins & ~0x02u) | (uint8_t)(clk << 1));
    return (uint8_t)((v->orb & v->ddrb) | (pins & (uint8_t)~v->ddrb));
}

static uint8_t via_read(bbc_machine_t *m, via_t *v, uint8_t offset,
                        int is_user)
{
    uint8_t value = 0xFFu;

    switch (offset)
    {
    case 0x0:
        if (is_user != 0)
        {
            value = user_port_b_read(m, v);
        }
        else
        {
            value = m->system_rom_active != 0 ? (uint8_t)(v->orb | 0x30u)
                                              : v->orb;
        }
        v->ifr &= (uint8_t)~0x18u;
        break;
    case 0x1:
    case 0xF:
        value = (is_user == 0 && m->system_rom_active != 0)
                    ? system_slow_read(m, v)
                    : v->ora;
        v->ifr &= (uint8_t)~0x03u;
        break;
    case 0x2:
        value = v->ddrb;
        break;
    case 0x3:
        value = v->ddra;
        break;
    case 0x4:
        value = via_t1_low(v);
        v->ifr &= (uint8_t)~0x40u;
        break;
    case 0x5:
        value = via_t1_high(v);
        break;
    case 0x6:
        value = (uint8_t)(v->t1_latch & 0xFFu);
        break;
    case 0x7:
        value = (uint8_t)(v->t1_latch >> 8);
        break;
    case 0x8:
        value = (uint8_t)(v->t2_counter & 0xFFu);
        v->ifr &= (uint8_t)~0x20u;
        break;
    case 0x9:
        value = (uint8_t)(v->t2_counter >> 8);
        break;
    case 0xA:
        value = v->sr;
        via_sr_start(v);
        break;
    case 0xB:
        value = v->acr;
        break;
    case 0xC:
        value = v->pcr;
        break;
    case 0xD:
        value = (uint8_t)(v->ifr & 0x7Fu);
        if ((v->ifr & v->ier & 0x7Fu) != 0u)
        {
            value |= 0x80u;
        }
        break;
    case 0xE:
        value = (uint8_t)(v->ier | 0x80u);
        break;
    default:
        break;
    }
    return value;
}

static void via_write(bbc_machine_t *m, via_t *v, uint8_t offset,
                      uint8_t value, int is_user)
{
    uint8_t old_pcr;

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
        v->ifr &= (uint8_t)~0x18u;
        via_wire_update(m, v);
        break;
    case 0x1:
    case 0xF:
        v->ora = value;
        if (is_user == 0 && m->system_rom_active != 0 &&
            m->via_latch[0] == 0u)
        {
            sound_bus_write(m, v);
        }
        if (is_user == 0 && m->system_rom_active != 0 &&
            m->via_latch[3] == 0u &&
            key_any_in_column(m, (int)(value & 0x0Fu)) != 0)
        {
            v->ifr |= 0x01u;
        }
        if (is_user == 0 && m->system_rom_active != 0 &&
            m->rtc_ce != 0 && m->via_latch[2] != 0u &&
            m->via_latch[1] == 0u)
        {
            rtc_write_reg(m, value);
        }
        if (is_user == 0 && m->system_rom_active != 0 &&
            m->via_latch[3] == 0u)
        {
            /* Manual keyboard column test drives CA2 through IFR bit 0.
             * Preserve the flag just set for the selected column, and drop
             * stale handshake bits from unrelated port writes. */
            v->ifr &= (uint8_t)~0x02u;
        }
        else
        {
            v->ifr &= (uint8_t)~0x03u;
        }
        break;
    case 0x2:
        v->ddrb = value;
        via_wire_update(m, v);
        break;
    case 0x3:
    {
        uint8_t old_bus = (uint8_t)((v->ora & v->ddra) | (uint8_t)~v->ddra);

        v->ddra = value;
        /* Turning Port A pins to outputs changes the bus under a held
         * write enable. */
        if (is_user == 0 && m->system_rom_active != 0 &&
            m->via_latch[0] == 0u &&
            (uint8_t)((v->ora & v->ddra) | (uint8_t)~v->ddra) != old_bus)
        {
            sound_bus_write(m, v);
        }
        break;
    }
    case 0x4:
        v->t1_latch = (uint16_t)((v->t1_latch & 0xFF00u) | value);
        v->ifr &= (uint8_t)~0x40u;
        break;
    case 0x5:
        v->t1_latch = (uint16_t)((v->t1_latch & 0x00FFu) |
                                 ((uint16_t)value << 8));
        v->t1_counter = v->t1_latch;
        v->t1_running = 1;
        v->ifr &= (uint8_t)~0x40u;
        break;
    case 0x6:
        v->t1_latch = (uint16_t)((v->t1_latch & 0xFF00u) | value);
        break;
    case 0x7:
        v->t1_latch = (uint16_t)((v->t1_latch & 0x00FFu) |
                                 ((uint16_t)value << 8));
        break;
    case 0x8:
        v->t2_latch = (uint16_t)((v->t2_latch & 0xFF00u) | value);
        v->ifr &= (uint8_t)~0x20u;
        break;
    case 0x9:
        v->t2_latch = (uint16_t)((v->t2_latch & 0x00FFu) |
                                 ((uint16_t)value << 8));
        v->t2_counter = v->t2_latch;
        v->t2_running = 1;
        v->ifr &= (uint8_t)~0x20u;
        break;
    case 0xA:
        v->sr = value;
        via_sr_start(v);
        break;
    case 0xB:
        if ((v->acr & 0x40u) != 0u && (value & 0x40u) == 0u)
        {
            v->t1_running = 0;
        }
        if (((v->acr ^ value) & 0x1Cu) != 0u)
        {
            v->sr_run = 0;
            v->sr_count = 0;
            v->cb1_out = 1u;
        }
        v->acr = value;
        via_wire_update(m, v);
        break;
    case 0xC:
        old_pcr = v->pcr;
        v->pcr = value;
        if (is_user != 0 &&
            (old_pcr & 0x0Eu) == 0x0Cu && (value & 0x0Eu) == 0x0Eu)
        {
            if (m->printer_len < sizeof(m->printer_bytes))
            {
                m->printer_bytes[m->printer_len++] = v->ora;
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
        break;
    case 0xD:
        v->ifr &= (uint8_t)~value;
        break;
    case 0xE:
        if ((value & 0x80u) != 0u)
        {
            v->ier |= (uint8_t)(value & 0x7Fu);
        }
        else
        {
            v->ier &= (uint8_t)~(value & 0x7Fu);
        }
        break;
    default:
        break;
    }
}

static void via_tick(bbc_machine_t *m, via_t *v)
{
    via_sr_tick(m, v);
    if (v->t1_running != 0)
    {
        if (v->t1_counter > 0u)
        {
            v->t1_counter--;
        }
        if (v->t1_counter == 0u)
        {
            v->ifr |= 0x40u;
            if ((v->acr & 0x40u) != 0u)
            {
                v->t1_counter = v->t1_latch;
            }
            else
            {
                v->t1_running = 0;
            }
        }
    }
    /* ACR bit 5 makes T2 count PB6 pulses, which nothing drives yet.
     * Otherwise it counts down every cycle, flags once at zero and runs on. */
    if ((v->acr & 0x20u) == 0u)
    {
        v->t2_counter--;
        if (v->t2_counter == 0u && v->t2_running != 0)
        {
            v->ifr |= 0x20u;
            v->t2_running = 0;
        }
    }
}

/* IRQ output: the receive latch, or TDRE while control bits 6-5 are 01. */
static int acia_irq(const bbc_machine_t *m)
{
    return m->acia_irq_line != 0 ||
           ((m->acia_control & 0x60u) == 0x20u &&
            (m->acia_status & 0x02u) != 0u);
}

static uint8_t acia_status_value(const bbc_machine_t *m)
{
    return (uint8_t)((m->acia_status & (uint8_t)~0x8Cu) |
                     (m->serial_cts != 0 ? 0x08u : 0u) |
                     (m->acia_dcd_latched != 0 || m->acia_dcd_in != 0
                          ? 0x04u : 0u) |
                     (acia_irq(m) != 0 ? 0x80u : 0u));
}

static uint8_t acia_read(bbc_machine_t *m, uint16_t addr)
{
    if ((addr & 1u) == 0u)
    {
        m->acia_status_read = 1;
        return acia_status_value(m);
    }
    if (m->acia_status_read != 0)
    {
        m->acia_dcd_latched = 0;
        m->acia_status_read = 0;
    }
    m->acia_status &= (uint8_t)~(0x01u | 0x20u);
    if ((m->acia_status & 0x21u) == 0u && m->acia_dcd_latched == 0)
    {
        m->acia_irq_line = 0;
    }
    return m->acia_rx_data;
}

static void acia_write(bbc_machine_t *m, uint16_t addr, uint8_t value)
{
    if ((addr & 1u) == 0u)
    {
        m->acia_control = value;
        if ((value & 0x03u) == 0x03u)
        {
            m->acia_dcd_latched = 0;
            m->cas_tx_active = 0;
            m->acia_status = 0x02u;
            m->acia_rx_data = 0;
            m->acia_pending = 0;
            m->acia_irq_line = 0;
        }
        else
        {
            m->acia_status &= (uint8_t)~0x70u;
            if (m->acia_pending == 0)
            {
                m->acia_status |= 0x02u;
            }
            else
            {
                m->acia_status &= (uint8_t)~0x02u;
            }
        }
        return;
    }

    if (m->serial_cts != 0 && (m->ula & 0x40u) != 0u)
    {
        if (m->serial_tx_len < sizeof(m->serial_tx))
        {
            m->serial_tx[m->serial_tx_len++] = value;
        }
        m->acia_status |= 0x02u;
    }
    else
    {
        m->acia_pending = 1;
        m->acia_pending_byte = value;
        m->acia_status &= (uint8_t)~0x02u;
    }
}

/* CPU cycles for one received frame: serial ULA receive rate (bits 5-3),
 * ACIA clock divider (control bits 1-0) and word format (bits 4-2). */
static uint64_t acia_frame_cycles(const bbc_machine_t *m)
{
    static const uint32_t rate64[8] = {19200u, 1200u, 4800u, 150u,
                                       9600u, 300u, 2400u, 75u};
    static const uint8_t frame_bits[8] = {11u, 11u, 10u, 10u,
                                          11u, 10u, 11u, 11u};
    uint32_t baud = rate64[(m->ula >> 3) & 7u];
    uint64_t cycles;

    if ((m->acia_control & 0x03u) == 0x00u)
    {
        baud *= 64u;
    }
    else if ((m->acia_control & 0x03u) == 0x01u)
    {
        baud *= 4u;
    }
    cycles = 2000000u * (uint64_t)frame_bits[(m->acia_control >> 2) & 7u] /
             baud;
    return cycles < 16u ? 16u : cycles;
}

static void acia_set_dcd(bbc_machine_t *m, int level)
{
    if (level != 0 && m->acia_dcd_in == 0)
    {
        m->acia_dcd_latched = 1;
        if ((m->acia_control & 0x80u) != 0u)
        {
            m->acia_irq_line = 1;
        }
    }
    m->acia_dcd_in = level != 0;
}

static void acia_receive(bbc_machine_t *m, uint8_t value)
{
    if ((m->acia_status & 0x01u) != 0u)
    {
        m->acia_status |= 0x20u;
    }
    else
    {
        m->acia_rx_data = value;
        m->acia_status |= 0x01u;
    }
    if ((m->acia_control & 0x80u) != 0u)
    {
        m->acia_irq_line = 1;
    }
}

/* Bytes from the far end arrive one frame apart while RS423 is selected
 * and the ACIA is out of reset. */
static void serial_rx_tick(bbc_machine_t *m)
{
    if (m->serial_rx_head == m->serial_rx_tail ||
        m->cycles < m->serial_rx_due ||
        (m->ula & 0x40u) == 0u || (m->acia_control & 0x03u) == 0x03u)
    {
        return;
    }
    acia_receive(m, m->serial_rx_queue[m->serial_rx_head]);
    m->serial_rx_head = (m->serial_rx_head + 1u) %
                        sizeof(m->serial_rx_queue);
    m->serial_rx_due = m->cycles + acia_frame_cycles(m);
}

static void ula_write(bbc_machine_t *m, uint8_t value)
{
    m->ula = value;
    int motor_was = m->cassette_motor;

    m->cassette_motor = (value & 0x80u) != 0u ? 1 : 0;
    if (m->cassette_motor != 0 && motor_was == 0)
    {
        /* Recording restarts at each motor-on edge. */
        m->tape_out_level0 = m->tape_out_level;
        m->tape_out_count = 0;
        m->tape_out_u = 0;
        m->tape_out_next_u = 0;
        m->tape_out_recorded = 1;
    }
    if (m->cassette_motor == 0 || (value & 0x40u) != 0u)
    {
        m->tape_high_run = 0;
        acia_set_dcd(m, 0);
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
static void drive_control_write(bbc_machine_t *m, uint8_t value)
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

/* Model B: 32 KB RAM, one sideways bank from ROMSEL, MOS 1.20 at &C000.
 * SHEILA devices repeat through their blocks. Unconnected addresses read
 * back the floating bus, which holds the high byte of the address. */

static uint8_t mem_read_b(bbc_machine_t *m, uint16_t addr)
{
    if (addr < 0x8000u)
    {
        return m->base[addr];
    }
    if (addr < 0xC000u)
    {
        int slot = m->romsel & 0x0Fu;
        return m->slot_kind[slot] != SLOT_ABSENT
                   ? m->slots[slot][addr - 0x8000u]
                   : (uint8_t)(addr >> 8);
    }
    if (addr < 0xFC00u || addr >= 0xFF00u)
    {
        return m->system_rom_active != 0 ? m->system_rom[addr - 0xC000u]
                                         : m->stub[addr & 0xFFu];
    }
    if (addr < 0xFE00u)
    {
        return (uint8_t)(addr >> 8);
    }
    switch (addr & 0xFFE0u)
    {
    case 0xFE00u:
        if (addr < 0xFE08u)
        {
            return (addr & 1u) == 0u ? m->crtc_address
                                     : m->crtc[m->crtc_address & 0x1Fu];
        }
        return addr < 0xFE10u ? acia_read(m, addr) : 0xFEu;
    case 0xFE80u:
        return i8271_read(&m->fdc, addr & 7u, m->cycles);
    case 0xFE40u:
        return via_read(m, &m->sysvia, (uint8_t)(addr & 0x0Fu), 0);
    case 0xFE60u:
        return via_read(m, &m->uservia, (uint8_t)(addr & 0x0Fu), 1);
    default:
        return 0xFEu;
    }
}

static void mem_write_b(bbc_machine_t *m, uint16_t addr, uint8_t value)
{
    if (addr < 0x8000u)
    {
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
    if (addr < 0xFE00u || addr >= 0xFF00u)
    {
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
                m->crtc[m->crtc_address & 0x1Fu] = value;
            }
        }
        else
        {
            acia_write(m, addr, value);
        }
        return;
    case 0xFE10u:
        if (addr < 0xFE18u)
        {
            ula_write(m, value);
        }
        return;
    case 0xFE20u:
        if ((addr & 1u) == 0u)
        {
            m->video_ula_control = value;
        }
        else
        {
            m->video_ula_palette[(value >> 4) & 0x0Fu] = value;
        }
        return;
    case 0xFE30u:
        m->romsel = (uint8_t)(value & 0x0Fu);
        return;
    case 0xFE40u:
    case 0xFE50u:
        via_write(m, &m->sysvia, (uint8_t)(addr & 0x0Fu), value, 0);
        return;
    case 0xFE60u:
    case 0xFE70u:
        via_write(m, &m->uservia, (uint8_t)(addr & 0x0Fu), value, 1);
        return;
    case 0xFE80u:
    case 0xFE90u:
        i8271_write(&m->fdc, addr & 7u, value, m->cycles);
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
            m->acccon = value;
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
            drive_control_write(m, value);
        }
    }
    else if ((addr & 0xFFF8u) != 0xFE38u)
    {
        mem_write_b(m, addr, value);
    }
}

static uint8_t mem_read(bbc_machine_t *m, uint16_t addr)
{
    if (m->model == BBC_MODEL_B)
    {
        return mem_read_b(m, addr);
    }
    if (m->model == BBC_MODEL_BPLUS)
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
        if (addr == 0xFE00u)
        {
            return m->crtc_address;
        }
        if (addr == 0xFE01u)
        {
            return m->crtc[m->crtc_address & 0x1Fu];
        }
        if (addr >= 0xFE08u && addr <= 0xFE0Fu)
        {
            return acia_read(m, addr);
        }
        if (addr == 0xFE10u)
        {
            return m->ula;
        }
        if (addr >= 0xFE18u && addr <= 0xFE1Au)
        {
            return 0xFFu;
        }
        if (addr >= 0xFE28u && addr <= 0xFE2Fu)
        {
            return wd1770_read(&m->wdc, addr & 3u, m->cycles);
        }
        if (addr >= 0xFE24u && addr <= 0xFE27u)
        {
            return 0xFFu;
        }
        if (addr == 0xFE20u)
        {
            return m->video_ula_control;
        }
        if (addr == 0xFE21u)
        {
            return m->video_ula_palette[m->crtc_address & 0x0Fu];
        }
        if (addr == 0xFE30u)
        {
            return m->romsel;
        }
        if (addr == 0xFE34u)
        {
            return m->acccon;
        }
        if (addr >= 0xFE40u && addr <= 0xFE4Fu)
        {
            return via_read(m, &m->sysvia, (uint8_t)(addr - 0xFE40u), 0);
        }
        if (addr >= 0xFE60u && addr <= 0xFE6Fu)
        {
            return via_read(m, &m->uservia, (uint8_t)(addr - 0xFE60u), 1);
        }
        return 0xFFu;
    }
    if (addr >= 0xE000u && addr <= 0xFBFFu)
    {
        return m->system_rom_active != 0
                   ? m->system_rom[addr - 0xC000u]
                   : 0;
    }
    if (addr >= 0xFC00u && addr <= 0xFDFFu)
    {
        if ((m->acccon & 0x20u) != 0u)
        {
            int slot = m->romsel & 0x0Fu;
            if (m->slot_kind[slot] != SLOT_ABSENT)
            {
                size_t offset = (addr >= 0xFD00u ? 0x3D00u : 0x3C00u) +
                                (addr & 0xFFu);
                return m->slots[slot][offset];
            }
            return 0;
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
            if (m->slot_kind[slot] != SLOT_ABSENT)
            {
                return m->slots[slot][addr - 0x8000u];
            }
        }
        return 0;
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

static void mem_write(bbc_machine_t *m, uint16_t addr, uint8_t value)
{
    if (m->model == BBC_MODEL_B)
    {
        mem_write_b(m, addr, value);
        return;
    }
    if (m->model == BBC_MODEL_BPLUS)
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
        if (addr == 0xFE00u)
        {
            m->crtc_address = value;
            return;
        }
        if (addr == 0xFE01u)
        {
            m->crtc[m->crtc_address & 0x1Fu] = value;
            return;
        }
        if (addr >= 0xFE08u && addr <= 0xFE0Fu)
        {
            acia_write(m, addr, value);
            return;
        }
        if (addr == 0xFE10u)
        {
            ula_write(m, value);
            return;
        }
        if (addr >= 0xFE28u && addr <= 0xFE2Fu)
        {
            wd1770_write(&m->wdc, addr & 3u, value, m->cycles);
            return;
        }
        if (addr >= 0xFE24u && addr <= 0xFE27u)
        {
            drive_control_write(m, value);
            return;
        }
        if ((addr & 0xFFF0u) == 0xFE20u)
        {
            if ((addr & 1u) == 0u)
            {
                m->video_ula_control = value;
            }
            else
            {
                m->video_ula_palette[(value >> 4) & 0x0Fu] = value;
            }
            return;
        }
        if (addr == 0xFE30u)
        {
            m->romsel = value;
            return;
        }
        if (addr == 0xFE34u)
        {
            m->acccon = value;
            return;
        }
        if (addr >= 0xFE40u && addr <= 0xFE4Fu)
        {
            via_write(m, &m->sysvia, (uint8_t)(addr - 0xFE40u), value, 0);
            return;
        }
        if (addr >= 0xFE60u && addr <= 0xFE6Fu)
        {
            via_write(m, &m->uservia, (uint8_t)(addr - 0xFE60u), value, 1);
            return;
        }
        return;
    }
    if (addr >= 0xFC00u && addr <= 0xFDFFu)
    {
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

static void osbyte_call(bbc_machine_t *m)
{
    uint8_t a = qe6502_get_a(&m->cpu);
    uint8_t x = qe6502_get_x(&m->cpu);

    if (a == 107u)
    {
        if (x == 0u)
        {
            m->acccon &= (uint8_t)~0x20u;
        }
        else if (x == 1u)
        {
            m->acccon |= 0x20u;
        }
    }
    else if (a == 140u)
    {
        unsigned code = x == 3u ? 5u : 1u;
        if ((m->ula & 0x40u) == 0u)
        {
            m->ula = (uint8_t)((m->ula & (uint8_t)~0x39u) |
                               ((code << 3) & 0x38u) | (code & 0x07u));
        }
    }
}

static void update_irq(bbc_machine_t *m)
{
    int level = 0;

    if ((m->uservia.ifr & m->uservia.ier & 0x7Fu) != 0u ||
        (m->sysvia.ifr & m->sysvia.ier & 0x7Fu) != 0u ||
        acia_irq(m) != 0 ||
        (m->model == BBC_MODEL_MASTER128 && (m->acccon & 0x80u) != 0u))
    {
        level = 1;
    }
    if (level != m->last_irq && m->cpu_active != 0)
    {
        qe6502_irq_assert(&m->cpu, (uint8_t)level);
        m->last_irq = level;
    }
}

static void process_key_events(bbc_machine_t *m)
{
    while (m->key_head != m->key_tail)
    {
        bbc_key_event_t *event = &m->key_events[m->key_head];
        int row;
        int col;

        if (event->due > m->cycles)
        {
            break;
        }
        row = (event->ikn >> 4) & 7;
        col = event->ikn & 15;
        m->key_matrix[row][col] = event->down;
        m->sysvia.ifr |= 0x01u;
        m->key_head = (m->key_head + 1u) %
                      (sizeof(m->key_events) / sizeof(m->key_events[0]));
    }
}

static void fdc_tick(bbc_machine_t *m)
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
    if (nmi != m->last_nmi && m->cpu_active != 0)
    {
        qe6502_nmi_assert(&m->cpu, (uint8_t)nmi);
        m->last_nmi = nmi;
    }
}

/* Cassette bit rate from the ACIA divider: /16 is 1200 baud, /64 is 300. */
static uint32_t cassette_baud(const bbc_machine_t *m)
{
    return (m->acia_control & 0x03u) == 0x02u ? 300u : 1200u;
}

/* Tape tick of the sampling point in bit j of the current frame, 0.6 of
 * the way in: past the first full cycle of a 1200 Hz zero and clear of
 * the half-cycle edges of a 2400 Hz one. */
static uint64_t cassette_sample_time(const bbc_machine_t *m, unsigned bit)
{
    return m->cas_rx_start +
           (uint64_t)(10u * bit + 6u) * 1600000u / cassette_baud(m);
}

static void cassette_tick(bbc_machine_t *m)
{
    unsigned format = (m->acia_control >> 2) & 7u;
    unsigned data_bits = format >= 4u ? 8u : 7u;
    unsigned frame_bits = data_bits +
                          ((format < 4u || format >= 6u) ? 1u : 0u);

    m->tape_time += 8u;
    while (m->tape_next < m->tape_edge_count &&
           m->tape_edges[m->tape_next] <= m->tape_time)
    {
        uint64_t edge = m->tape_edges[m->tape_next++];
        /* 2400 Hz half-cycles are 3333 ticks, 1200 Hz ones 6667. */
        m->tape_tone = edge - m->tape_last_edge < 5000u ? 1 : 0;
        /* Serial ULA carrier detect: about 50 ms of unbroken high tone
         * raises DCD, the first low-tone half-cycle drops it. */
        if (m->tape_tone == 0)
        {
            m->tape_high_run = 0;
            acia_set_dcd(m, 0);
        }
        else if (m->tape_high_run < 240u && ++m->tape_high_run == 240u)
        {
            acia_set_dcd(m, 1);
        }
        if (m->tape_tone == 0 && m->cas_rx_active == 0)
        {
            m->cas_rx_active = 1;
            m->cas_rx_start = m->tape_last_edge;
            m->cas_rx_bit = 1u;
            m->cas_rx_shift = 0u;
        }
        m->tape_last_edge = edge;
    }
    if (m->cas_rx_pending != 0 && m->tape_time >= m->cas_rx_due)
    {
        m->cas_rx_pending = 0;
        if ((m->acia_control & 0x03u) != 0x03u)
        {
            acia_receive(m, m->cas_rx_byte);
            if (m->cas_rx_framing != 0)
            {
                m->acia_status |= 0x10u;
            }
        }
    }
    if (m->cas_rx_active != 0 &&
        m->tape_time >= cassette_sample_time(m, m->cas_rx_bit))
    {
        if (m->cas_rx_bit <= frame_bits)
        {
            m->cas_rx_shift |= (unsigned)m->tape_tone << (m->cas_rx_bit - 1u);
            m->cas_rx_bit++;
        }
        else
        {
            /* Stop bit: the byte latches at the end of the frame. */
            m->cas_rx_active = 0;
            m->cas_rx_pending = 1;
            m->cas_rx_byte = (uint8_t)(m->cas_rx_shift &
                                       ((1u << data_bits) - 1u));
            m->cas_rx_framing = m->tape_tone == 0;
            m->cas_rx_due = m->cas_rx_start +
                            (uint64_t)(frame_bits + 2u) * 16000000u /
                                cassette_baud(m);
        }
    }
}

static void tape_out_edge(bbc_machine_t *m, uint64_t tick)
{
    if (m->tape_out_count == m->tape_out_cap)
    {
        size_t next_cap = m->tape_out_cap != 0 ? m->tape_out_cap * 2u : 8192u;
        uint64_t *grown = (uint64_t *)realloc(
            m->tape_out_edges, next_cap * sizeof(*grown));
        if (grown == NULL)
        {
            return;
        }
        m->tape_out_edges = grown;
        m->tape_out_cap = next_cap;
    }
    m->tape_out_edges[m->tape_out_count++] = tick;
}

/* Next output bit: the frame being shifted, else a byte waiting in TDR,
 * else idle mark. TDR empties at the bit boundary that loads it. */
static int cassette_next_bit(bbc_machine_t *m)
{
    if (m->cas_tx_active == 0 && m->acia_pending != 0)
    {
        unsigned format = (m->acia_control >> 2) & 7u;
        unsigned data_bits = format >= 4u ? 8u : 7u;
        unsigned value = m->acia_pending_byte & ((1u << data_bits) - 1u);
        unsigned bits = 1u + data_bits;

        m->cas_tx_frame = value << 1;
        if (format < 4u || format >= 6u)
        {
            unsigned ones = 0;
            for (unsigned v = value; v != 0u; v >>= 1)
            {
                ones += v & 1u;
            }
            /* Odd formats are 1, 3 and 7; parity makes the count odd. */
            if (((ones & 1u) != 0u) != ((format & 1u) != 0u))
            {
                m->cas_tx_frame |= 1u << bits;
            }
            bits++;
        }
        m->cas_tx_frame |= 1u << bits;
        bits++;
        if (format < 2u || format == 4u)
        {
            m->cas_tx_frame |= 1u << bits;
            bits++;
        }
        m->cas_tx_bits = bits;
        m->cas_tx_active = 1;
        m->acia_pending = 0;
        m->acia_status |= 0x02u;
    }
    if (m->cas_tx_active != 0)
    {
        int bit = (int)(m->cas_tx_frame & 1u);
        m->cas_tx_frame >>= 1;
        if (--m->cas_tx_bits == 0u)
        {
            m->cas_tx_active = 0;
        }
        return bit;
    }
    return 1;
}

static void cassette_out_tick(bbc_machine_t *m)
{
    m->tape_out_u += 24u;
    while (m->tape_out_u >= m->tape_out_next_u)
    {
        if (m->tape_out_next_u != 0u)
        {
            m->tape_out_level ^= 1;
            if (m->cassette_motor != 0)
            {
                tape_out_edge(m, (m->tape_out_next_u + 1u) / 3u);
            }
        }
        if (m->cas_tx_halves == 0u)
        {
            m->cas_tx_bit = cassette_next_bit(m);
            m->cas_tx_halves = (m->cas_tx_bit != 0 ? 4u : 2u) *
                               (cassette_baud(m) == 300u ? 4u : 1u);
        }
        m->cas_tx_halves--;
        m->tape_out_next_u += m->cas_tx_bit != 0 ? 10000u : 20000u;
    }
}

static void machine_tick(bbc_machine_t *m)
{
    m->cycles++;
    process_key_events(m);
    serial_rx_tick(m);
    fdc_tick(m);
    if ((m->cycles % BBC_MACHINE_FIELD_CYCLES) == 0u)
    {
        m->sysvia.ifr |= 0x02u;
        m->fields++;
    }
    if (m->system_rom_active != 0 && m->via_latch[3] != 0u &&
        (m->cycles & 31u) == 0u && key_any_down(m) != 0)
    {
        m->sysvia.ifr |= 0x01u;
    }
    if ((m->cycles & 1u) == 0u)
    {
        via_tick(m, &m->sysvia);
        via_tick(m, &m->uservia);
    }
    if (m->tape_attached != 0 && m->cassette_motor != 0 &&
        (m->ula & 0x40u) == 0u)
    {
        cassette_tick(m);
    }
    if ((m->ula & 0x40u) == 0u &&
        (m->cassette_motor != 0 || m->acia_pending != 0 ||
         m->cas_tx_active != 0 || m->cas_tx_halves != 0u))
    {
        cassette_out_tick(m);
    }
    if (m->printer_ack_pending != 0 &&
        m->cycles >= m->printer_ack_due)
    {
        m->uservia.ifr |= 0x02u;
        m->printer_ack_pending = 0;
    }
    update_irq(m);
}

static void step_cpu(bbc_machine_t *m)
{
    qe6502_tick_t tick;
    uint8_t data;
    int is_fetch;

    if (m->cpu_active == 0)
    {
        return;
    }
    tick = m->tick;
    is_fetch = qe6502_is_fetch(tick) != 0u ? 1 : 0;
    m->access_fetch = is_fetch;
    update_irq(m);

    if (qe6502_is_jammed(tick) != 0u)
    {
        m->cycles++;
        return;
    }

    if (m->system_rom_active == 0 && is_fetch != 0 &&
        tick.address == 0xFFEEu)
    {
        output_char(m, qe6502_get_a(&m->cpu));
        data = 0x60u;
    }
    else if (m->system_rom_active == 0 && is_fetch != 0 &&
             tick.address == 0xFFF4u)
    {
        osbyte_call(m);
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
    machine_tick(m);
}

/* Battery-backed configuration bytes of a Master 128 with MOS 3.20. They
 * sit in the MC146818 RAM from register &0E and are read and written by
 * *CONFIGURE and OSBYTE &A1/&A2. MOS 3.20 has no default table: its R-reset
 * clears them and marks the ROM slots present, which leaves no language or
 * filing system. These are the settings of a configured machine:
 *   5      &C9  LANG 12 (BASIC), FILE 9 (DFS)
 *   6, 7   &FF  every ROM slot inserted
 *   10     &17  MODE 7, TV 0,1
 *   11     &0A  FDRIVE 2, SHCAPS
 *   12, 13      DELAY 30, REPEAT 5
 *   15     &35  TUBE, BAUD 5 (9600), PRINT 1 (parallel)
 *   16     &A6  LOUD, EXTUBE, SCROLL, NOBOOT, DATA 5 (8N1)
 * TUBE only makes the MOS look for a co-processor at reset. */
#define CMOS_USER_BASE 0x0Eu
static const uint8_t k_master128_cmos[BBC_MACHINE_CMOS_SIZE - CMOS_USER_BASE] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0xC9, 0xFF, 0xFF,
    0x12, 0x00, 0x17, 0x0A, 0x1E, 0x05, 0x00, 0x35,
    0xA6, 0x00
};

bbc_machine_t *bbc_machine_create(void)
{
    bbc_machine_t *m = (bbc_machine_t *)calloc(1, sizeof(*m));

    if (m == NULL)
    {
        return NULL;
    }
    user_port_reset(m);
    m->language_slot = 0;
    m->serial_cts = 1;
    m->last_irq = -1;
    i8271_init(&m->fdc);
    wd1770_init(&m->wdc);
    sn76489_reset(&m->sound);
    m->rtc[0x0Au] = 0x26u;
    m->rtc[0x0Bu] = 0x06u;
    m->rtc[0x0Du] = 0x80u;
    memcpy(&m->rtc[CMOS_USER_BASE], k_master128_cmos,
           sizeof(k_master128_cmos));
    setup_system_stubs(m);
    return m;
}

void bbc_machine_destroy(bbc_machine_t *machine)
{
    if (machine != NULL)
    {
        free(machine->tape_edges);
        free(machine->tape_out_edges);
    }
    free(machine);
}

void bbc_machine_set_model(bbc_machine_t *machine, bbc_model_t model)
{
    if (machine != NULL)
    {
        machine->model = model;
    }
}

bbc_model_t bbc_machine_model(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->model : BBC_MODEL_MASTER128;
}

void bbc_machine_set_language_slot(bbc_machine_t *machine, int slot)
{
    if (machine != NULL && valid_slot(slot))
    {
        machine->language_slot = slot;
    }
}

int bbc_machine_set_slot_rom(bbc_machine_t *machine, int slot,
                             const uint8_t *data, size_t size)
{
    if (machine == NULL || !valid_slot(slot) || data == NULL ||
        size != BBC_MACHINE_ROM_SIZE)
    {
        return -1;
    }
    memcpy(machine->slots[slot], data, BBC_MACHINE_ROM_SIZE);
    machine->slot_kind[slot] = SLOT_ROM;
    return 0;
}

void bbc_machine_set_slot_ram(bbc_machine_t *machine, int slot)
{
    if (machine == NULL || !valid_slot(slot))
    {
        return;
    }
    memset(machine->slots[slot], 0, BBC_MACHINE_ROM_SIZE);
    machine->slot_kind[slot] = SLOT_RAM;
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

/* Reads the BBC-CASSETTE-CAPTURE 1 text format: header lines, then one
 * "<tick> <level>" line per edge. Only the edge ticks matter here. */
static int tape_parse(bbc_machine_t *m, const uint8_t *data, size_t size)
{
    size_t pos = 0;
    size_t count = 0;
    size_t cap = 0;
    uint64_t *edges = NULL;
    uint64_t last = 0;

    while (pos < size)
    {
        size_t start = pos;
        while (pos < size && data[pos] != '\n')
        {
            pos++;
        }
        if (data[start] >= '0' && data[start] <= '9')
        {
            uint64_t tick = 0;
            size_t i = start;
            while (i < pos && data[i] >= '0' && data[i] <= '9')
            {
                tick = tick * 10u + (uint64_t)(data[i] - '0');
                i++;
            }
            if (i < pos && data[i] == ' ' && (count == 0 || tick > last))
            {
                if (count == cap)
                {
                    size_t next_cap = cap != 0 ? cap * 2u : 4096u;
                    uint64_t *grown = (uint64_t *)realloc(
                        edges, next_cap * sizeof(*edges));
                    if (grown == NULL)
                    {
                        free(edges);
                        return -1;
                    }
                    edges = grown;
                    cap = next_cap;
                }
                edges[count++] = tick;
                last = tick;
            }
        }
        pos++;
    }
    free(m->tape_edges);
    m->tape_edges = edges;
    m->tape_edge_count = count;
    m->tape_next = 0;
    m->tape_time = 0;
    m->tape_last_edge = 0;
    m->tape_tone = 1;
    m->tape_high_run = 0;
    m->cas_rx_active = 0;
    m->cas_rx_pending = 0;
    return 0;
}

int bbc_machine_load_tape(bbc_machine_t *machine, const uint8_t *data,
                          size_t size)
{
    if (machine == NULL || data == NULL || tape_parse(machine, data, size) != 0)
    {
        return -1;
    }
    machine->tape_attached = 1;
    return 0;
}

typedef struct
{
    char ch;
    uint8_t ikn;
    uint8_t shift;
} bbc_key_map_t;

static const bbc_key_map_t key_char_map[] = {
    {' ', 0x62u, 0u}, {'!', 0x30u, 1u}, {'"', 0x31u, 1u},
    {'#', 0x11u, 1u}, {'$', 0x12u, 1u}, {'%', 0x13u, 1u},
    {'&', 0x34u, 1u}, {'\'', 0x24u, 1u}, {'(', 0x15u, 1u},
    {')', 0x26u, 1u}, {'*', 0x48u, 1u}, {'+', 0x57u, 1u},
    {',', 0x66u, 0u}, {'-', 0x17u, 0u}, {'.', 0x67u, 0u},
    {'/', 0x68u, 0u}, {'0', 0x27u, 0u}, {'1', 0x30u, 0u},
    {'2', 0x31u, 0u}, {'3', 0x11u, 0u}, {'4', 0x12u, 0u},
    {'5', 0x13u, 0u}, {'6', 0x34u, 0u}, {'7', 0x24u, 0u},
    {'8', 0x15u, 0u}, {'9', 0x26u, 0u}, {':', 0x48u, 0u},
    {';', 0x57u, 0u}, {'<', 0x66u, 1u}, {'=', 0x17u, 1u},
    {'>', 0x67u, 1u}, {'?', 0x68u, 1u}, {'@', 0x47u, 0u},
    {'A', 0x41u, 1u}, {'B', 0x64u, 1u}, {'C', 0x52u, 1u},
    {'D', 0x32u, 1u}, {'E', 0x22u, 1u}, {'F', 0x43u, 1u},
    {'G', 0x53u, 1u}, {'H', 0x54u, 1u}, {'I', 0x25u, 1u},
    {'J', 0x45u, 1u}, {'K', 0x46u, 1u}, {'L', 0x56u, 1u},
    {'M', 0x65u, 1u}, {'N', 0x55u, 1u}, {'O', 0x36u, 1u},
    {'P', 0x37u, 1u}, {'Q', 0x10u, 1u}, {'R', 0x33u, 1u},
    {'S', 0x51u, 1u}, {'T', 0x23u, 1u}, {'U', 0x35u, 1u},
    {'V', 0x63u, 1u}, {'W', 0x21u, 1u}, {'X', 0x42u, 1u},
    {'Y', 0x44u, 1u}, {'Z', 0x61u, 1u}, {'a', 0x41u, 0u},
    {'b', 0x64u, 0u}, {'c', 0x52u, 0u}, {'d', 0x32u, 0u},
    {'e', 0x22u, 0u}, {'f', 0x43u, 0u}, {'g', 0x53u, 0u},
    {'h', 0x54u, 0u}, {'i', 0x25u, 0u}, {'j', 0x45u, 0u},
    {'k', 0x46u, 0u}, {'l', 0x56u, 0u}, {'m', 0x65u, 0u},
    {'n', 0x55u, 0u}, {'o', 0x36u, 0u}, {'p', 0x37u, 0u},
    {'q', 0x10u, 0u}, {'r', 0x33u, 0u}, {'s', 0x51u, 0u},
    {'t', 0x23u, 0u}, {'u', 0x35u, 0u}, {'v', 0x63u, 0u},
    {'w', 0x21u, 0u}, {'x', 0x42u, 0u}, {'y', 0x44u, 0u},
    {'z', 0x61u, 0u}
};

static int lookup_char_key(char ch, uint8_t *ikn, int *shift)
{
    size_t i;

    if (ch == '\r' || ch == '\n')
    {
        *ikn = 0x49u;
        *shift = 0;
        return 0;
    }
    for (i = 0; i < sizeof(key_char_map) / sizeof(key_char_map[0]); i++)
    {
        if (key_char_map[i].ch == ch)
        {
            *ikn = key_char_map[i].ikn;
            *shift = key_char_map[i].shift != 0u;
            return 0;
        }
    }
    return -1;
}

static int lookup_named_key(const char *name, uint8_t *ikn)
{
    if (strcmp(name, "return") == 0 || strcmp(name, "enter") == 0)
    {
        *ikn = 0x49u;
    }
    else if (strcmp(name, "space") == 0)
    {
        *ikn = 0x62u;
    }
    else if (strcmp(name, "shift") == 0)
    {
        *ikn = 0x00u;
    }
    else if (strcmp(name, "ctrl") == 0 || strcmp(name, "control") == 0)
    {
        *ikn = 0x01u;
    }
    else if (strcmp(name, "escape") == 0 || strcmp(name, "esc") == 0)
    {
        *ikn = 0x70u;
    }
    else if (strcmp(name, "tab") == 0)
    {
        *ikn = 0x60u;
    }
    else if (strcmp(name, "delete") == 0 || strcmp(name, "backspace") == 0)
    {
        *ikn = 0x59u;
    }
    else if (strcmp(name, "copy") == 0)
    {
        *ikn = 0x69u;
    }
    else if (strcmp(name, "caps_lock") == 0 || strcmp(name, "capslock") == 0)
    {
        *ikn = 0x40u;
    }
    else if (strcmp(name, "shift_lock") == 0 || strcmp(name, "shiftlock") == 0)
    {
        *ikn = 0x50u;
    }
    else if (strcmp(name, "left") == 0)
    {
        *ikn = 0x19u;
    }
    else if (strcmp(name, "right") == 0)
    {
        *ikn = 0x79u;
    }
    else if (strcmp(name, "up") == 0)
    {
        *ikn = 0x39u;
    }
    else if (strcmp(name, "down") == 0)
    {
        *ikn = 0x29u;
    }
    else if (name[0] != '\0' && name[1] == '\0')
    {
        int shift;
        return lookup_char_key(name[0], ikn, &shift);
    }
    else
    {
        return -1;
    }
    return 0;
}

static void queue_key_abs(bbc_machine_t *m, uint64_t due, uint8_t ikn,
                          int down)
{
    size_t next = (m->key_tail + 1u) %
                  (sizeof(m->key_events) / sizeof(m->key_events[0]));

    if (next == m->key_head)
    {
        return;
    }
    m->key_events[m->key_tail].due = due;
    m->key_events[m->key_tail].ikn = ikn;
    m->key_events[m->key_tail].down = (uint8_t)(down != 0 ? 1u : 0u);
    m->key_tail = next;
}

static uint64_t key_next_time(bbc_machine_t *m, uint64_t delay)
{
    uint64_t base = m->key_next_cycle;

    if (base < m->cycles)
    {
        base = m->cycles;
    }
    base += delay;
    m->key_next_cycle = base;
    return base;
}

int bbc_machine_load_system_rom(bbc_machine_t *machine, const uint8_t *data,
                                size_t size)
{
    size_t fixed_offset;
    size_t slot_offset;
    size_t i;

    if (machine == NULL || data == NULL)
    {
        return -1;
    }
    if (size == BBC_MACHINE_SYSTEM_ROM_SIZE)
    {
        uint16_t reset_first = (uint16_t)data[0x3FFCu] |
                               ((uint16_t)data[0x3FFDu] << 8);
        uint16_t reset_last = (uint16_t)data[0x1FFF0u + 0x0Cu] |
                              ((uint16_t)data[0x1FFF0u + 0x0Du] << 8);
        if (reset_first >= 0xC000u)
        {
            fixed_offset = 0;
            slot_offset = BBC_MACHINE_ROM_SIZE;
        }
        else if (reset_last >= 0xC000u)
        {
            fixed_offset = 7u * BBC_MACHINE_ROM_SIZE;
            slot_offset = 0;
        }
        else
        {
            return -1;
        }
        memcpy(machine->system_rom, data + fixed_offset,
               BBC_MACHINE_ROM_SIZE);
        for (i = 0; i < 7u; i++)
        {
            memcpy(machine->slots[9u + i],
                   data + slot_offset + i * BBC_MACHINE_ROM_SIZE,
                   BBC_MACHINE_ROM_SIZE);
            machine->slot_kind[9u + i] = SLOT_ROM;
        }
        machine->system_rom_partial = 0;
    }
    else if (size == 2u * BBC_MACHINE_ROM_SIZE)
    {
        /* A B+ 27256: BASIC in one half and the MOS, with its reset vector,
         * in the other. BASIC goes in slot 15. */
        uint16_t reset_last = (uint16_t)data[0x7FFCu] |
                              ((uint16_t)data[0x7FFDu] << 8);
        uint16_t reset_first = (uint16_t)data[0x3FFCu] |
                               ((uint16_t)data[0x3FFDu] << 8);
        if (reset_last >= 0xC000u)
        {
            fixed_offset = BBC_MACHINE_ROM_SIZE;
            slot_offset = 0;
        }
        else if (reset_first >= 0xC000u)
        {
            fixed_offset = 0;
            slot_offset = BBC_MACHINE_ROM_SIZE;
        }
        else
        {
            return -1;
        }
        memcpy(machine->system_rom, data + fixed_offset,
               BBC_MACHINE_ROM_SIZE);
        memcpy(machine->slots[15], data + slot_offset, BBC_MACHINE_ROM_SIZE);
        machine->slot_kind[15] = SLOT_ROM;
        machine->system_rom_partial = 1;
    }
    else if (size == BBC_MACHINE_ROM_SIZE)
    {
        memcpy(machine->system_rom, data, BBC_MACHINE_ROM_SIZE);
        machine->system_rom_partial = 1;
    }
    else
    {
        return -1;
    }
    machine->system_rom_active = 1;
    for (i = 4u; i <= 7u && machine->model == BBC_MODEL_MASTER128; i++)
    {
        if (machine->slot_kind[i] == SLOT_ABSENT)
        {
            bbc_machine_set_slot_ram(machine, (int)i);
        }
    }
    return 0;
}

int bbc_machine_has_system_rom(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->system_rom_active : 0;
}

int bbc_machine_key_named(bbc_machine_t *machine, const char *key, int down)
{
    uint8_t ikn;
    uint64_t hold = 2500u;

    if (machine == NULL || key == NULL ||
        lookup_named_key(key, &ikn) != 0)
    {
        return -1;
    }
    if (machine->system_rom_active != 0)
    {
        /* MOS latches a key on one 100 Hz timer tick and translates it on
         * the next, so keep the key down for at least two timer ticks. */
        hold = 50000u;
    }
    if (down != 0)
    {
        queue_key_abs(machine, key_next_time(machine, 500u), ikn, 1);
        queue_key_abs(machine, key_next_time(machine, hold), ikn, 0);
        if (machine->system_rom_active != 0)
        {
            /* Same gap as typed text: MOS misses a key pressed straight
             * after this release. */
            (void)key_next_time(machine, hold);
        }
    }
    else
    {
        queue_key_abs(machine, key_next_time(machine, 500u), ikn, 0);
    }
    return 0;
}

/* MOS latches a key on one 100 Hz keyboard scan and reads it on the next,
 * so a tap shorter than two scans could be missed. */
#define BBC_KEY_MIN_HOLD 50000u

int bbc_machine_key(bbc_machine_t *machine, int ikn, int down)
{
    uint64_t due;

    if (machine == NULL || ikn < 0 || ikn > 0x7F)
    {
        return -1;
    }
    due = machine->cycles;
    if (machine->key_live_due > due)
    {
        due = machine->key_live_due;
    }
    if (down != 0)
    {
        machine->key_down_at[ikn] = due;
    }
    else if (machine->key_down_at[ikn] + BBC_KEY_MIN_HOLD > due)
    {
        due = machine->key_down_at[ikn] + BBC_KEY_MIN_HOLD;
    }
    machine->key_live_due = due;
    queue_key_abs(machine, due, (uint8_t)ikn, down);
    return 0;
}

int bbc_machine_type_text(bbc_machine_t *machine, const char *text)
{
    size_t i;
    int system_rom;
    uint64_t press_delay;
    uint64_t shift_delay;
    uint64_t hold;
    uint64_t shift_release_delay;
    uint64_t gap;

    if (machine == NULL || text == NULL)
    {
        return -1;
    }
    system_rom = machine->system_rom_active != 0;
    press_delay = system_rom ? 500u : 400u;
    shift_delay = system_rom ? 500u : 800u;
    hold = system_rom ? 50000u : 2000u;
    shift_release_delay = system_rom ? 1000u : 600u;
    gap = system_rom ? 50000u : 0u;
    for (i = 0; text[i] != '\0'; i++)
    {
        uint8_t ikn;
        int shift;

        if (lookup_char_key(text[i], &ikn, &shift) != 0)
        {
            continue;
        }
        if (system_rom != 0)
        {
            int caps = (machine->base[0x025A] & 0x10u) == 0u;
            int shift_lock = (machine->base[0x025A] & 0x20u) == 0u;
            int letter = (text[i] >= 'A' && text[i] <= 'Z') ||
                         (text[i] >= 'a' && text[i] <= 'z');

            if (caps != 0 && letter != 0)
            {
                shift ^= 1;
            }
            if (shift_lock != 0)
            {
                shift ^= 1;
            }
        }
        if (shift != 0)
        {
            queue_key_abs(machine, key_next_time(machine, 400u), 0x00u, 1);
            queue_key_abs(machine, key_next_time(machine, shift_delay), ikn, 1);
            queue_key_abs(machine, key_next_time(machine, hold), ikn, 0);
            queue_key_abs(machine, key_next_time(machine, shift_release_delay),
                          0x00u, 0);
        }
        else
        {
            queue_key_abs(machine, key_next_time(machine, press_delay), ikn, 1);
            queue_key_abs(machine, key_next_time(machine, hold), ikn, 0);
        }
        if (gap != 0u)
        {
            (void)key_next_time(machine, gap);
        }
    }
    return 0;
}

static void start_cpu(bbc_machine_t *m)
{
    uint16_t entry = 0x8100u;
    int slot = m->language_slot;

    if (m->system_rom_active != 0)
    {
        entry = (uint16_t)m->system_rom[0x3FFCu] |
                ((uint16_t)m->system_rom[0x3FFDu] << 8);
    }
    else if (valid_slot(slot) && m->slot_kind[slot] != SLOT_ABSENT &&
             m->slots[slot][0] == 0x4Cu)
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

    if (kind == BBC_MACHINE_RESET_COLD)
    {
        memset(machine->base, 0, sizeof(machine->base));
        memset(machine->base + 0x7C00u, 0x20, 1024u);
        memset(machine->lynne, 0, sizeof(machine->lynne));
        memset(machine->lynne + 0x4C00u, 0x20, 1024u);
        memset(machine->andy, 0, sizeof(machine->andy));
        memset(machine->hazel, 0, sizeof(machine->hazel));
        for (i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
        {
            if (machine->slot_kind[i] == SLOT_RAM)
            {
                memset(machine->slots[i], 0, BBC_MACHINE_ROM_SIZE);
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
        machine->key_head = 0;
        machine->key_tail = 0;
        machine->key_next_cycle = 0;
        memset(machine->key_down_at, 0, sizeof(machine->key_down_at));
        machine->key_live_due = 0;
        machine->cassette_motor = 0;
        memset(&machine->sysvia, 0, sizeof(machine->sysvia));
        memset(&machine->uservia, 0, sizeof(machine->uservia));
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
        user_port_reset(machine);
        machine->user_ca1 = 0;
        machine->user_ca2 = 0;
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
        sn76489_reset(&machine->sound);
        machine->sound_cycles = 0;
        machine->main_row = 0;
        machine->main_col = 0;
        machine->lynne_row = 0;
        machine->lynne_col = 0;
        setup_system_stubs(machine);
    }
    else
    {
        memset(&machine->sysvia, 0, sizeof(machine->sysvia));
        memset(&machine->uservia, 0, sizeof(machine->uservia));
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
    }
    i8271_reset(&machine->fdc);
    drive_control_write(machine, 0);
    start_cpu(machine);
}

void bbc_machine_run_cycles(bbc_machine_t *machine, uint64_t cycles)
{
    uint64_t i;

    if (machine == NULL)
    {
        return;
    }
    for (i = 0; i < cycles; i++)
    {
        step_cpu(machine);
    }
    sound_catch_up(machine);
}

size_t bbc_machine_take_audio(bbc_machine_t *machine, int16_t *out,
                              size_t cap)
{
    if (machine == NULL)
    {
        return 0;
    }
    sound_catch_up(machine);
    return sn76489_take(&machine->sound, out, cap);
}

void bbc_machine_run_field(bbc_machine_t *machine)
{
    bbc_machine_run_cycles(machine, BBC_MACHINE_FIELD_CYCLES);
}

uint64_t bbc_machine_cycles(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->cycles : 0;
}

void bbc_machine_set_serial_line(bbc_machine_t *machine, bbc_serial_line_t line,
                                 int asserted)
{
    if (machine == NULL)
    {
        return;
    }
    switch (line)
    {
    case BBC_SERIAL_LINE_RTS:
        machine->serial_rts = asserted != 0;
        break;
    case BBC_SERIAL_LINE_CTS:
        machine->serial_cts = asserted != 0;
        if (asserted != 0 && machine->acia_pending != 0)
        {
            if (machine->serial_tx_len < sizeof(machine->serial_tx))
            {
                machine->serial_tx[machine->serial_tx_len++] =
                    machine->acia_pending_byte;
            }
            machine->acia_pending = 0;
            machine->acia_status |= 0x02u;
        }
        break;
    case BBC_SERIAL_LINE_DCD:
        machine->serial_dcd = asserted != 0;
        break;
    case BBC_SERIAL_LINE_BREAK:
        machine->serial_break = asserted != 0;
        break;
    default:
        break;
    }
}

void bbc_machine_serial_rx(bbc_machine_t *machine, const uint8_t *data,
                           size_t size)
{
    size_t i;

    if (machine == NULL || data == NULL)
    {
        return;
    }
    if (machine->serial_rx_head == machine->serial_rx_tail)
    {
        machine->serial_rx_due = machine->cycles +
                                 acia_frame_cycles(machine);
    }
    for (i = 0; i < size; i++)
    {
        size_t next = (machine->serial_rx_tail + 1u) %
                      sizeof(machine->serial_rx_queue);
        if (next == machine->serial_rx_head)
        {
            break;
        }
        machine->serial_rx_queue[machine->serial_rx_tail] = data[i];
        machine->serial_rx_tail = next;
    }
}

void bbc_machine_set_printer_ack(bbc_machine_t *machine, int enabled)
{
    if (machine == NULL)
    {
        return;
    }
    machine->printer_ack = enabled != 0;
    if (machine->printer_ack != 0 && machine->printer_pending != 0)
    {
        machine->printer_ack_pending = 1;
        machine->printer_ack_due = machine->cycles + 100u;
        machine->printer_pending = 0;
    }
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

/* The card sees MOSI on PB0 and the clock wire; its MISO goes to CB2. */
static void mmc_lines(void *ctx, uint8_t pb, int clk, int cb2)
{
    bbc_machine_t *m = (bbc_machine_t *)ctx;
    int miso = sdcard_clock(&m->mmc_card, clk, pb & 1u);

    (void)cb2;
    if (miso != m->uservia.cb2_ext)
    {
        bbc_machine_via_pin(m, BBC_VIA_PIN_CB2, miso);
    }
}

int bbc_machine_attach_mmb(bbc_machine_t *machine,
                           const mmc_backing_t *backing, int writable)
{
    sdcard_dev_t dev;
    bbc_user_port_t port;

    if (machine == NULL || backing == NULL)
    {
        return -1;
    }
    if (mmc_volume_init(&machine->mmc_vol, backing) != 0)
    {
        return -1;
    }
    mmc_volume_device(&machine->mmc_vol, &dev);
    dev.write_protect = writable == 0;
    sdcard_init(&machine->mmc_card, &dev);
    machine->mmc_attached = 1;
    machine->user_cb1_pinned = 1;
    machine->uservia.cb1_ext = 1u;
    user_port_sync(machine);
    memset(&port, 0, sizeof(port));
    port.ctx = machine;
    port.lines = mmc_lines;
    bbc_machine_set_user_port(machine, &port);
    bbc_machine_via_pin(machine, BBC_VIA_PIN_CB2,
                        sdcard_miso(&machine->mmc_card));
    return 0;
}

void bbc_machine_detach_mmb(bbc_machine_t *machine)
{
    if (machine != NULL && machine->mmc_attached != 0)
    {
        machine->mmc_attached = 0;
        machine->user_cb1_pinned = 0;
        machine->uservia.cb1_ext = 0u;
        user_port_sync(machine);
        bbc_machine_set_user_port(machine, NULL);
        bbc_machine_via_pin(machine, BBC_VIA_PIN_CB2, 0);
    }
}

void bbc_machine_via_pin(bbc_machine_t *machine, bbc_via_pin_t pin, int high)
{
    int level = high != 0;
    int old;

    if (machine == NULL)
    {
        return;
    }
    switch (pin)
    {
    case BBC_VIA_PIN_CB1:
        machine->user_cb1_pinned = 1;
        machine->uservia.cb1_ext = (uint8_t)level;
        via_wire_update(machine, &machine->uservia);
        break;
    case BBC_VIA_PIN_CB2:
        old = machine->uservia.cb2_ext;
        machine->uservia.cb2_ext = (uint8_t)level;
        if (old != level && !level)
        {
            unsigned mode = (unsigned)((machine->uservia.pcr >> 5) & 0x07u);
            if (mode == 0u || mode == 2u || mode == 4u)
            {
                machine->uservia.ifr |= 0x08u;
            }
        }
        user_port_notify(machine);
        break;
    case BBC_VIA_PIN_CA1:
        old = machine->user_ca1;
        machine->user_ca1 = level;
        if (old != level)
        {
            int positive = (machine->uservia.pcr & 0x01u) != 0u;
            if ((level && positive) || (!level && !positive))
            {
                machine->uservia.ifr |= 0x02u;
            }
        }
        break;
    case BBC_VIA_PIN_CA2:
        old = machine->user_ca2;
        machine->user_ca2 = level;
        if (old != level)
        {
            unsigned mode = (unsigned)((machine->uservia.pcr >> 1) & 0x07u);
            if ((mode <= 1u && !level) || ((mode == 2u || mode == 3u) && level))
            {
                machine->uservia.ifr |= 0x01u;
            }
        }
        break;
    default:
        break;
    }
}

void bbc_machine_text_snapshot(const bbc_machine_t *machine, char *out,
                               size_t cap)
{
    const uint8_t *screen;
    size_t pos = 0;
    unsigned start = 0;
    int row;
    int col;

    if (out == NULL || cap == 0)
    {
        return;
    }
    out[0] = '\0';
    if (machine == NULL)
    {
        return;
    }
    screen = display_shadow(machine) ? machine->lynne + 0x4C00u
                 : machine->base + 0x7C00u;
    /* With MA13 set the CRTC addresses the 1 KB MODE 7 screen, and the MOS
     * scrolls it by moving the start address round that buffer. */
    if ((machine->crtc[12] & 0x20u) != 0u)
    {
        start = ((unsigned)machine->crtc[12] << 8) | machine->crtc[13];
    }
    for (row = 0; row < BBC_MACHINE_TEXT_ROWS; row++)
    {
        for (col = 0; col < BBC_MACHINE_TEXT_COLS; col++)
        {
            unsigned offset = start + (unsigned)(row * BBC_MACHINE_TEXT_COLS +
                                                 col);
            unsigned char ch =
                (unsigned char)(screen[offset & 0x3FFu] & 0x7Fu);
            if (pos + 2u >= cap)
            {
                out[pos] = '\0';
                return;
            }
            if (ch < 32u || ch > 126u)
            {
                ch = ' ';
            }
            out[pos++] = (char)ch;
        }
        if (row + 1 < BBC_MACHINE_TEXT_ROWS)
        {
            if (pos + 2u >= cap)
            {
                out[pos] = '\0';
                return;
            }
            out[pos++] = '\n';
        }
    }
    out[pos] = '\0';
}

int bbc_machine_text_contains(const bbc_machine_t *machine, const char *text)
{
    char snapshot[(BBC_MACHINE_TEXT_ROWS * (BBC_MACHINE_TEXT_COLS + 1)) + 1];

    if (text == NULL)
    {
        return 0;
    }
    bbc_machine_text_snapshot(machine, snapshot, sizeof(snapshot));
    return strstr(snapshot, text) != NULL ? 1 : 0;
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
    *count = machine->tape_out_count;
    *initial_level = machine->tape_out_level0;
    *duration_ticks = machine->tape_out_u / 3u;
    return machine->tape_out_edges;
}

int bbc_machine_cassette_motor(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->cassette_motor : 0;
}

const uint8_t *bbc_machine_serial_tx(const bbc_machine_t *machine,
                                     size_t *size_out)
{
    if (size_out != NULL)
    {
        *size_out = machine != NULL ? machine->serial_tx_len : 0;
    }
    return machine != NULL ? machine->serial_tx : NULL;
}

const uint8_t *bbc_machine_printer_bytes(const bbc_machine_t *machine,
                                         size_t *size_out)
{
    if (size_out != NULL)
    {
        *size_out = machine != NULL ? machine->printer_len : 0;
    }
    return machine != NULL ? machine->printer_bytes : NULL;
}

size_t bbc_machine_printer_strobes(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->printer_strobes : 0;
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
    state.ram_high = shadow ? machine->lynne - 0x3000 : machine->base;
    state.teletext_font =
        machine->have_teletext_font ? machine->teletext_font : NULL;
    state.field = machine->fields;
    bbc_video_render(&state, frame);
}

uint32_t bbc_machine_field_count(const bbc_machine_t *machine)
{
    return machine != NULL ? machine->fields : 0u;
}

uint16_t bbc_machine_pc(const bbc_machine_t *machine)
{
    return machine != NULL ? qe6502_get_pc(&machine->cpu) : 0;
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
    if (addr >= 0xFF00u)
    {
        return machine->system_rom_active != 0
                   ? machine->system_rom[addr - 0xC000u]
                   : machine->stub[addr - 0xFF00u];
    }
    if (addr >= 0xFE00u)
    {
        if (addr == 0xFE00u)
        {
            return machine->crtc_address;
        }
        if (addr == 0xFE01u)
        {
            return machine->crtc[machine->crtc_address & 0x1Fu];
        }
        if (addr == 0xFE30u)
        {
            return machine->romsel;
        }
        if (addr == 0xFE34u)
        {
            return machine->acccon;
        }
        return 0;
    }
    if (addr >= 0xE000u && addr <= 0xFBFFu)
    {
        return machine->system_rom_active != 0
                   ? machine->system_rom[addr - 0xC000u]
                   : 0;
    }
    if (addr >= 0xFC00u && addr <= 0xFDFFu)
    {
        if ((acccon & 0x20u) != 0u)
        {
            int slot = machine->romsel & 0x0Fu;
            if (machine->slot_kind[slot] != SLOT_ABSENT)
            {
                size_t offset = (addr >= 0xFD00u ? 0x3D00u : 0x3C00u) +
                                (addr & 0xFFu);
                return machine->slots[slot][offset];
            }
            return 0;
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
            if (machine->slot_kind[slot] != SLOT_ABSENT)
            {
                return machine->slots[slot][addr - 0x8000u];
            }
        }
        return 0;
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

int bbc_machine_insert_disc(bbc_machine_t *machine, int drive, uint8_t *data,
                            size_t size, int sides, bbc_disc_layout_t layout,
                            int writable)
{
    if (machine == NULL)
    {
        return -1;
    }
    if (machine->model == BBC_MODEL_B)
    {
        return layout == BBC_DISC_DFS
                   ? i8271_insert(&machine->fdc, drive, data, size, sides,
                                  writable)
                   : -1;
    }
    return layout == BBC_DISC_DFS
               ? wd1770_insert(&machine->wdc, drive, data, size, sides, 10, 0,
                               writable)
               : wd1770_insert(&machine->wdc, drive, data, size, sides, 16, 1,
                               writable);
}

void bbc_machine_eject_disc(bbc_machine_t *machine, int drive)
{
    if (machine != NULL)
    {
        i8271_eject(&machine->fdc, drive);
        wd1770_eject(&machine->wdc, drive);
    }
}

int bbc_machine_take_disc_dirty(bbc_machine_t *machine, int drive)
{
    int dirty;

    if (machine == NULL || drive < 0 || drive >= I8271_DRIVES)
    {
        return 0;
    }
    if (machine->model == BBC_MODEL_B)
    {
        dirty = machine->fdc.drive[drive].dirty;
        machine->fdc.drive[drive].dirty = 0;
    }
    else
    {
        dirty = machine->wdc.drive[drive].dirty;
        machine->wdc.drive[drive].dirty = 0;
    }
    return dirty;
}

int bbc_machine_keys_pending(const bbc_machine_t *machine)
{
    if (machine == NULL)
    {
        return 0;
    }
    return machine->key_head != machine->key_tail ||
           machine->cycles < machine->key_next_cycle;
}
