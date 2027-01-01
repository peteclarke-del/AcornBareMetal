#ifndef BBC_MACHINE_INTERNAL_H
#define BBC_MACHINE_INTERNAL_H

/* The BBC machine's private state, shared by the .c files that implement it.
 * Nothing outside src/emulator/bbc includes this header. */

#include "bbc_amx.h"
#include "bbc_rtc_clock.h"
#include "../shared/aqr.h"
#include "sd_spi.h"
#include "acorn_cpu.h"
#include "acorn_debug.h"
#include "acorn_text.h"
#include "bbc_carrier.h"
#include "bbc_machine.h"
#include "bbc_vidlog.h"
#include "i8271.h"
#include "keyq.h"

/* Host cycles between catch-ups of the parasite. */
#define BBC_TUBE_STEP 16u

/* Pending key events; the ring keeps one slot free. */
#define BBC_KEY_EVENTS 4096u
#include "mmc_volume.h"
#include "sdcard.h"
#include "sn76489.h"
#include "tape.h"
#include "tape_src.h"
#include "tape_write.h"
#include "tube_run.h"
#include "bus1m.h"
#include "via6522.h"
#include "bbc_adc.h"
#include "wd1770.h"

#include <qe6502/qe6502.h>

#include <stddef.h>
#include <stdint.h>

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
    SLOT_RAM = 2,
    SLOT_RAM_LOCKED = 3, /* RAM that ignores writes */
    SLOT_RAM_AQR = 4,    /* a bank of an AQR: writes go to its store too */
    SLOT_CARRIER = 5     /* a ROM carrier board, read through carrier[slot] */
};

static inline int bbc_slot_is_ram(uint8_t kind)
{
    return kind >= SLOT_RAM && kind <= SLOT_RAM_AQR;
}

struct bbc_machine
{
    bbc_model_t model;
    uint8_t base[BASE_RAM_SIZE];
    uint8_t lynne[LYNNE_SIZE];
    uint8_t andy[ANDY_SIZE];
    uint8_t hazel[HAZEL_SIZE];
    uint8_t slots[BBC_MACHINE_SLOT_COUNT][BBC_MACHINE_ROM_SIZE];
    uint8_t slot_kind[BBC_MACHINE_SLOT_COUNT];
    int ram16; /* Model B with 16K: &4000 to &7FFF mirrors &0000 to &3FFF */
    /* A main-RAM board on the Model B replaces &3000 to &7FFF (or all of
     * &0000 to &7FFF) while xmode is set. bx is non-zero when either that or
     * ram16 changes the plain RAM write. */
    int bx;
    int xlatch; /* bbc_xram_latch_t, 0 when no board is fitted */
    int xmode;  /* 0 board off, 1 &3000 up, 2 whole 32K */
    uint8_t xram[BASE_RAM_SIZE];
    uint16_t slot_nv; /* banks whose RAM survives a cold reset */
    uint16_t lock_on; /* banks write protected at power on */
    uint8_t abr[2];   /* first bank of the ABR in each Master slot, plus 1 */
    aqr_t aqr[2];     /* the AQR in each Master slot */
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
    uint64_t acia_pending_cycle;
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

    via6522_t sysvia;
    via6522_t uservia;
    /* CPU cycle from which a VIA has something to do beyond counting. The
     * counters are brought up to date when a register is accessed. */
    uint64_t via_due;
    bbc_adc_t adc;
    /* System VIA port B bits held low by the joystick fire buttons. */
    uint8_t fire_pb;
    bbc_user_port_t user_dev;
    int mmc_attached;
    int amx_attached;
    bbc_amx_t amx;
    mmc_volume_t mmc_vol;
    sdcard_t mmc_card;
    uint8_t user_seen_pb;
    uint8_t user_seen_clk;
    uint8_t user_seen_cb2;
    uint8_t user_seen_ca2;
    int user_in_notify;
    int user_cb1_pinned; /* something drives the clock wire */

    int tape_attached;
    int cassette_motor;
    /* Tape in: edge ticks (16 MHz) from the capture, played while the motor
     * runs with cassette selected. */
    tape_src_t *tape_src;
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
    uint8_t cas_rx_errors;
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
    tape_edges_t tape_out;
    tape_writer_t tape_wr;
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
    bbc_rtc_clock_t rtc_clock;
    uint8_t rtc_irq;          /* the MC146818 IRQ output */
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
    uint8_t key_ghost[8][16];  /* keys that read down through a rectangle */
    uint8_t key_ghosting;      /* model the matrix ghost keys */
    keyq_t keyq;
    uint64_t key_next_cycle;
    /* Live key presses: when each key went down, and the latest event. */
    uint64_t key_down_at[128];
    uint64_t key_live_due;

    uint8_t drive_control;
    uint64_t sound_cycles;
    int last_nmi;

    qe6502_t cpu;
    qe6502_tick_t tick;
    int cpu_active;
    int access_fetch;
    /* What the MOS printed, followed from OSWRCH: the text of the modes that
     * have no text screen in memory. wrch_target is the address WRCHV points
     * at, refreshed each field; a fetch there with A set is one character. */
    acorn_text_t text;
    uint32_t wrch_target;
    int text_pending;
    uint8_t text_char;
    uint16_t text_pc;
    int prev_fetch_hazel;
    int prev_fetch_paged;
    uint64_t cycles;
    uint64_t cpu_ticks;        /* CPU ticks made while overclocked */
    uint8_t cpu_ratio;         /* CPU ticks per hardware cycle; 1 = off */
    uint64_t video_due;        /* cycle of the next CRTC event */
    uint8_t wait;              /* 1 MHz access: held cycles left, plus one */
    tube_t *tube;              /* fitted by the caller, not owned */
    uint32_t tube_due;         /* host cycles to the next parasite catch-up */
    uint8_t tube_irq;          /* the Tube's host interrupt level as of tube_irq_gen */
    unsigned tube_irq_gen;
    bus1m_t *bus;              /* 1 MHz bus devices, owned */
    uint8_t tube_internal;     /* Master: the Tube answers when ITU is set */
    int main_row;
    int main_col;
    int lynne_row;
    int lynne_col;

    /* The controllers sit by cycles, which the run loop tests every cycle;
     * their state is large, so it must not push other hot fields away. */
    i8271_t fdc;
    wd1770_t wdc;

    /* Last, so the fields the run loop reads keep their offsets. */
    /* Video changes during the frame in progress and the frame before. */
    bbc_vidlog_t vlog[2];
    uint8_t vlog_cur;
    bbc_crtc_t video;          /* the 6845 counters */
    uint8_t video_flags;       /* what happens at video_due */
    uint64_t vlog_start;
    acorn_debug_t *dbg; /* NULL until the debugger is enabled */

    /* Bulk the run loop touches rarely, kept out of the span between the
     * fields it reads every cycle. */
    keyq_event_t keyq_ev[BBC_KEY_EVENTS];
    sn76489_t sound;

    /* The MasterSD: after everything the machine runs on, so none of those
     * fields move. */
    sd_spi_t msd;     /* the MasterSD cartridge's SD interface */
    int msd_fitted;
    uint8_t msd_image[BBC_MACHINE_ROM_SIZE]; /* MMFS, put back at power on */
    int msd_bank;                            /* its RAM bank, plus 1 */

    /* Last, for the same reason. */
    struct bbc_carrier *carrier[BBC_MACHINE_SLOT_COUNT]; /* SLOT_CARRIER only */
};

/* The run loop reads the VIAs, the CPU, cycles and the controllers every
 * cycle. If they spread over more than a few tens of KB the compiler spends
 * a register and spills the bus address, costing about 1.5% per field. */
_Static_assert(offsetof(bbc_machine_t, wdc) + offsetof(wd1770_t, due) -
                       offsetof(bbc_machine_t, sysvia) < 65536u,
               "the per-cycle fields are spread too far apart");
_Static_assert(offsetof(bbc_machine_t, wdc) + offsetof(wd1770_t, due) -
                       offsetof(bbc_machine_t, cycles) < 32768u,
               "wdc is too far from cycles");
_Static_assert(offsetof(bbc_machine_t, keyq_ev) > offsetof(bbc_machine_t, dbg) &&
                       offsetof(bbc_machine_t, sound) >
                               offsetof(bbc_machine_t, dbg),
               "the key queue and sound state belong after the hot fields");

/* bbc_rtc.c */
uint8_t bbc_rtc_read(bbc_machine_t *m);
void bbc_rtc_write(bbc_machine_t *m, uint8_t value);
void bbc_rtc_defaults(bbc_machine_t *m);
void bbc_rtc_run(bbc_machine_t *m);
void bbc_rtc_set_time(bbc_machine_t *m, unsigned year, unsigned month,
                      unsigned day, unsigned hour, unsigned minute,
                      unsigned second);

/* bbc_sound.c */
void bbc_sound_catch_up(bbc_machine_t *m);
void bbc_sound_bus_write(bbc_machine_t *m, const via6522_t *v);

/* bbc_serial.c: the 6850 ACIA and the RS423 port; the tape feeds the ACIA
 * too. */
void bbc_acia_set_dcd(bbc_machine_t *m, int level);
void bbc_acia_receive(bbc_machine_t *m, uint8_t value);
void bbc_acia_receive_frame(bbc_machine_t *m, uint8_t value, uint8_t errors);
uint8_t bbc_acia_frame_errors(unsigned format, unsigned shift, int stop_high);
uint8_t bbc_acia_read(bbc_machine_t *m, uint16_t addr);
uint8_t bbc_acia_peek(const bbc_machine_t *m, uint16_t addr);
void bbc_acia_write(bbc_machine_t *m, uint16_t addr, uint8_t value);
void bbc_serial_rx_run(bbc_machine_t *m);

#define ACIA_ST_FE 0x10u
#define ACIA_ST_PE 0x40u

/* IRQ output: the receive latch, or TDRE while control bits 6-5 are 01. */
static inline int bbc_acia_irq(const bbc_machine_t *m)
{
    return m->acia_irq_line != 0 ||
           ((m->acia_control & 0x60u) == 0x20u &&
            (m->acia_status & 0x02u) != 0u);
}

/* Called every cycle: only a queued received byte needs the body. */
static inline void bbc_serial_rx_tick(bbc_machine_t *m)
{
    if (m->serial_rx_head != m->serial_rx_tail)
    {
        bbc_serial_rx_run(m);
    }
}

/* bbc_cassette.c: called every cycle while the tape motor runs. */
void bbc_cassette_tick(bbc_machine_t *m);
void bbc_cassette_out_tick(bbc_machine_t *m);

/* The screen is in shadow RAM: ACCCON bit 0 on the Master, &FE34 bit 7 on
 * the B+. */
static inline int display_shadow(const bbc_machine_t *m)
{
    if (m->model == BBC_MODEL_MASTER128)
    {
        return (m->acccon & 0x01u) != 0u;
    }
    return m->model == BBC_MODEL_BPLUS && (m->acccon & 0x80u) != 0u;
}

/* Lock or release a RAM bank (bbc_rom.c). */
void bbc_slot_lock(bbc_machine_t *machine, int slot, int locked);

static inline int valid_slot(int slot)
{
    return slot >= 0 && slot < BBC_MACHINE_SLOT_COUNT;
}

/* bbc_keyboard.c: the key matrix, the timed key queue and typed text. */

/* MOS latches a key on one 100 Hz keyboard scan and reads it on the next,
 * so a tap shorter than two scans could be missed. */
#define BBC_KEY_MIN_HOLD 50000u
void bbc_key_events_run(bbc_machine_t *m);

static inline int bbc_key_is_down(const bbc_machine_t *m, int ikn)
{
    int row = (ikn >> 4) & 7;
    int col = ikn & 15;

    return (m->key_matrix[row][col] | m->key_ghost[row][col]) != 0u;
}

static inline int bbc_key_any_in_column(const bbc_machine_t *m, int col)
{
    int row;

    for (row = 1; row < 8; row++)
    {
        if ((m->key_matrix[row][col & 15] | m->key_ghost[row][col & 15]) != 0u)
        {
            return 1;
        }
    }
    return 0;
}

static inline int bbc_key_any_down(const bbc_machine_t *m)
{
    int col;

    for (col = 0; col < 16; col++)
    {
        if (bbc_key_any_in_column(m, col) != 0)
        {
            return 1;
        }
    }
    return 0;
}

/* Called every cycle: only a due queued event needs the body. */
static inline void bbc_key_events_tick(bbc_machine_t *m)
{
    if (keyq_pending(&m->keyq))
    {
        bbc_key_events_run(m);
    }
}

/* bbc_rom.c: ROM slots, the system ROM and the no-ROM stub mode. */
void bbc_stub_output_char(bbc_machine_t *m, uint8_t c);
void bbc_stub_osbyte(bbc_machine_t *m);
void bbc_setup_system_stubs(bbc_machine_t *m);

/* bbc_machine.c: the ADC's registers and its end-of-conversion line on the
 * system VIA's CB1. */
void bbc_adc_write_sync(bbc_machine_t *m, unsigned reg, uint8_t value);
void bbc_adc_finish(bbc_machine_t *m);

/* bbc_machine.c: user port edge trackers. */
void bbc_user_port_sync(bbc_machine_t *m);
void bbc_amx_service(bbc_machine_t *m);

/* bbc_machine.c: register paths shared with bbc_memmap.c. */
/* A VIA is run to the current cycle before anything reads or changes its
 * counters or timer set-up, and the due time is worked out again after. */
static inline void bbc_via_sync(const bbc_machine_t *m, via6522_t *v)
{
    uint64_t t = m->cycles >> 1;

    if (v->now < t)
    {
        via6522_run_to(v, t);
    }
}

static inline void bbc_via_settle(bbc_machine_t *m)
{
    uint64_t a = via6522_due(&m->sysvia);
    uint64_t b = via6522_due(&m->uservia);
    uint64_t d = a < b ? a : b;

    m->via_due = d == UINT64_MAX ? UINT64_MAX : d << 1;
}

uint8_t bbc_via_read(bbc_machine_t *m, via6522_t *v, uint8_t offset,
                     int user);
uint8_t bbc_via_peek(const bbc_machine_t *m, const via6522_t *v,
                     uint8_t offset, int user);
void bbc_via_write(bbc_machine_t *m, via6522_t *v, uint8_t offset,
                   uint8_t value, int user);
void bbc_ula_write(bbc_machine_t *m, uint8_t value);

/* Video register writes: store the value and, if it changed, log it at the
 * current cycle (bbc_machine.c). */
void bbc_video_note(bbc_machine_t *m, bbc_vev_kind_t kind, uint8_t reg,
                    uint8_t value);
void bbc_video_crtc_write(bbc_machine_t *m, uint8_t value);
void bbc_video_ula_write(bbc_machine_t *m, uint8_t value);
void bbc_video_palette_write(bbc_machine_t *m, uint8_t value);
void bbc_video_acccon_write(bbc_machine_t *m, uint8_t value);
void bbc_drive_control_write(bbc_machine_t *m, uint8_t value);

/* bbc_memmap.c */
uint8_t bbc_master_sheila_read(bbc_machine_t *m, uint16_t addr);
/* &FE00-&FEFF as the CPU would read it, changing nothing, on any model. */
uint8_t bbc_peek_io(const bbc_machine_t *m, uint16_t addr);
void bbc_master_sheila_write(bbc_machine_t *m, uint16_t addr, uint8_t value);


/* The Tube answers the host at &FEE0-&FEE7. A Master has an internal and an
 * external one: ACCCON bit 4 (ITU) picks which, and the fitted Tube answers
 * when that matches its kind. */
static inline int bbc_tube_visible(const bbc_machine_t *m)
{
    return m->tube != NULL &&
           (m->model != BBC_MODEL_MASTER128 ||
            ((m->acccon & 0x10u) != 0u) == (m->tube_internal != 0u));
}

/* A read of the paged-in sideways slot. Fitted ROM and RAM banks cost a range
 * test and a load; any other slot takes an out-of-line path, which answers
 * with the floating bus value its caller passes. */
uint8_t bbc_slot_read_cold(const bbc_machine_t *m, int slot, uint16_t off,
                           uint8_t floating);
uint8_t bbc_slot_peek_cold(const bbc_machine_t *m, int slot, uint16_t off);

static inline uint8_t bbc_slot_read(const bbc_machine_t *m, int slot,
                                    uint16_t off, uint8_t floating)
{
    uint8_t kind = m->slot_kind[slot];
    if (__builtin_expect((uint8_t)(kind - SLOT_ROM) <=
                             (uint8_t)(SLOT_RAM_AQR - SLOT_ROM), 1))
    {
        return m->slots[slot][off];
    }
    return bbc_slot_read_cold(m, slot, off, floating);
}

/* The byte a read would give, leaving a carrier's bank alone. */
static inline uint8_t bbc_slot_peek(const bbc_machine_t *m, int slot,
                                    uint16_t off)
{
    uint8_t kind = m->slot_kind[slot];
    if (__builtin_expect((uint8_t)(kind - SLOT_ROM) <=
                             (uint8_t)(SLOT_RAM_AQR - SLOT_ROM), 1))
    {
        return m->slots[slot][off];
    }
    return bbc_slot_peek_cold(m, slot, off);
}

#endif
