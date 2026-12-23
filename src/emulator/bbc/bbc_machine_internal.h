#ifndef BBC_MACHINE_INTERNAL_H
#define BBC_MACHINE_INTERNAL_H

/* The BBC machine's private state, shared by the .c files that implement it.
 * Nothing outside src/emulator/bbc includes this header. */

#include "bbc_machine.h"
#include "i8271.h"
#include "mmc_volume.h"
#include "sdcard.h"
#include "sn76489.h"
#include "tape.h"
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

#endif
