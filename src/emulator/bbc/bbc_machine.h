#ifndef BBC_MACHINE_H
#define BBC_MACHINE_H

#include <stddef.h>
#include <stdint.h>

#include "bbc_carrier.h"
#include "bus1m.h"
#include "joy.h"

#include "acorn_debug.h"
#include "acorn_hw.h"
#include "acorn_space.h"
#include "acorn_status.h"
#include "bbc_video.h"
#include "tape_src.h"
#include "mmc_volume.h"
#include "tube_run.h"

#define BBC_MACHINE_ROM_SIZE 16384u
#define BBC_MACHINE_SYSTEM_ROM_SIZE (8u * BBC_MACHINE_ROM_SIZE)
#define BBC_MACHINE_CMOS_SIZE 64u
#define BBC_MACHINE_SLOT_COUNT 16
#define BBC_MACHINE_FIELD_CYCLES 40000u
#define BBC_MACHINE_TEXT_COLS 40
#define BBC_MACHINE_TEXT_ROWS 25

typedef enum {
    BBC_MACHINE_RESET_COLD = 0,
    BBC_MACHINE_RESET_WARM,
    BBC_MACHINE_RESET_BREAK
} bbc_machine_reset_t;

typedef enum {
    BBC_SERIAL_LINE_RTS = 0,
    BBC_SERIAL_LINE_CTS,
    BBC_SERIAL_LINE_DCD,
    BBC_SERIAL_LINE_BREAK
} bbc_serial_line_t;

typedef enum {
    BBC_VIA_PIN_CB1 = 0,
    BBC_VIA_PIN_CB2,
    BBC_VIA_PIN_CA1,
    BBC_VIA_PIN_CA2,
    BBC_VIA_PIN_PB6
} bbc_via_pin_t;

/* A peripheral on the user port. lines runs whenever the effective PB output
 * levels (ORB masked by DDRB, undriven pins high), the shared PB1/CB1 clock
 * wire or the CB2 level changes. port_b_in, if set, gives the levels the
 * device drives on PB (1 for pins it leaves alone). The device drives CB2,
 * and CB1 while it is not an output, with bbc_machine_via_pin; lines may call
 * it. */
typedef struct {
    void *ctx;
    void (*lines)(void *ctx, uint8_t pb, int clk, int cb2);
    uint8_t (*port_b_in)(void *ctx);
} bbc_user_port_t;

typedef enum {
    BBC_MODEL_MASTER128 = 0,
    BBC_MODEL_B,
    BBC_MODEL_BPLUS,
    /* Not a BBC: selects the Electron in the configuration. */
    BBC_MODEL_ELECTRON
} bbc_model_t;

typedef struct bbc_machine bbc_machine_t;

bbc_machine_t *bbc_machine_create(void);
void bbc_machine_destroy(bbc_machine_t *machine);

/* Select the machine before loading ROMs. A new machine is a Master 128. */
void bbc_machine_set_model(bbc_machine_t *machine, bbc_model_t model);
/* Fit a Tube; the machine owns it from here and destroys the one it
 * replaces. A Master has an internal and an external
 * Tube; internal says which kind this is. NULL removes it. */
void bbc_machine_set_tube(bbc_machine_t *machine, tube_t *tube, int internal);
/* Joystick 0 or 1 on the analogue port: the X and Y channels and the fire
 * button on system VIA PB4 or PB5. Fire 2 has no pin on the BBC. */
void bbc_machine_set_stick(bbc_machine_t *machine, int port,
                           const joy_stick_t *stick);
/* The Master 128 clock: year is 2000 to 2099. Both return -1 on a machine
 * without one. */
int bbc_machine_rtc_get(bbc_machine_t *machine, unsigned f[6]);
int bbc_machine_rtc_set(bbc_machine_t *machine, const unsigned f[6]);
/* Set the clock from seconds since 1970 (UTC). -1 outside 2000 to 2099. */
int bbc_machine_rtc_set_unix(bbc_machine_t *machine, uint64_t seconds);
/* Model the keyboard matrix ghost key: three keys at the corners of a
 * rectangle of the matrix make the fourth read down. Off by default. */
void bbc_machine_set_key_ghosting(bbc_machine_t *machine, int on);
tube_t *bbc_machine_tube(const bbc_machine_t *machine);

/* The machine takes the bus and destroys it (and any bus it replaces). */
void bbc_machine_set_bus(bbc_machine_t *machine, bus1m_t *bus);
bus1m_t *bbc_machine_bus(const bbc_machine_t *machine);
/* Main RAM size: 16 or 32 on the Model B, 64 or 128 on the B+. Call after
 * the model is set and before the ROMs are loaded. */
void bbc_machine_set_ram_kb(bbc_machine_t *machine, int kb);

/* Model B main-RAM boards, by how the CPU switches them in. */
typedef enum
{
    BBC_XRAM_NONE,
    BBC_XRAM_WE32K, /* write &FFFC whole, &FFFE off, &FFFF from &3000 */
    BBC_XRAM_ARIES, /* write &FFFE off, &FFFF on from &3000 */
    BBC_XRAM_MEMEX  /* write &D000 on from &3000, &C000 off */
} bbc_xram_latch_t;

/* Fit a main-RAM board, or none. Model B only. */
void bbc_machine_set_main_ram(bbc_machine_t *machine, bbc_xram_latch_t latch);
bbc_model_t bbc_machine_model(const bbc_machine_t *machine);

void bbc_machine_set_language_slot(bbc_machine_t *machine, int slot);
int bbc_machine_set_slot_rom(bbc_machine_t *machine, int slot,
                             const uint8_t *data, size_t size);
/* A carrier board holding an image of the type's size. */
int bbc_machine_set_slot_carrier(bbc_machine_t *machine, int slot,
                                 bbc_carrier_type_t type, const uint8_t *data,
                                 size_t size);
/* The bank a carrier slot shows, or -1 when the slot holds no carrier. */
int bbc_machine_carrier_bank(const bbc_machine_t *machine, int slot);
void bbc_machine_set_slot_ram(bbc_machine_t *machine, int slot);
/* A locked RAM bank reads as RAM and ignores writes. */
void bbc_machine_set_slot_lock(bbc_machine_t *machine, int slot, int locked);
/* An ABR cartridge in Master slot 0 or 1 whose first bank is first_slot: its
 * lock registers answer when IFJ routes FRED to it. */
void bbc_machine_set_abr(bbc_machine_t *machine, int cart, int first_slot);
int bbc_machine_set_aqr(bbc_machine_t *machine, int cart, int first_slot);
/* The MasterSD cartridge's SD interface at &FC80/&FC81, reached with IFJ
 * set. A card attached with bbc_machine_attach_mmb goes to it while fitted. */
void bbc_machine_set_mastersd(bbc_machine_t *machine, int on);
/* The MMFS image the cartridge's RAM bank holds: its SWRAM build keeps its
 * workspace in the bank, so it is RAM, put back by a cold reset. Needs the
 * cartridge fitted and the bank set to RAM. */
int bbc_machine_set_mastersd_image(bbc_machine_t *machine, int slot,
                                   const uint8_t *data, size_t size);
/* A battery-backed bank keeps its contents over a cold reset. */
void bbc_machine_set_slot_nv(bbc_machine_t *machine, int slot, int nv);
/* The contents of the battery-backed banks, in bank order, for saving. Returns
 * their size, copying only if it fits in cap (out may be NULL to ask). */
/* The banks that are battery backed, as a bit mask. */
uint16_t bbc_machine_nv_banks(const bbc_machine_t *machine);
size_t bbc_machine_nv_read(const bbc_machine_t *machine, uint8_t *out,
                           size_t cap);
/* Put saved contents back. Returns -1 if size is not what the banks hold. */
int bbc_machine_nv_write(bbc_machine_t *machine, const uint8_t *data,
                         size_t size);
void bbc_machine_set_mode(bbc_machine_t *machine, const char *mode);
/* A tape image of any format tape_src reads; a size of 0 takes the tape out.
 * On failure returns -1 with the reason in err (which may be NULL). */
/* Put an opened tape in the deck (NULL takes it out); the machine owns it. */
void bbc_machine_set_tape(bbc_machine_t *machine, tape_src_t *src);
int bbc_machine_load_tape(bbc_machine_t *machine, const uint8_t *data,
                          size_t size, char *err, size_t errcap);
void bbc_machine_tape_rewind(bbc_machine_t *machine);
/* UEF chunks of what was sent to the cassette port since the last
 * saved_done, once the motor has stopped; NULL when there are none. */
const uint8_t *bbc_machine_tape_saved(const bbc_machine_t *machine,
                                      size_t *len);
void bbc_machine_tape_saved_done(bbc_machine_t *machine);
const tape_src_t *bbc_machine_tape(const bbc_machine_t *machine);
/* Sector image layouts: DFS is FM with 10 sectors a track (.ssd, .dsd),
 * ADFS MFM with 16 (.adf, .adl). The Model B 8271 reads DFS only. */
typedef enum
{
    BBC_DISC_DFS = 0,
    BBC_DISC_ADFS
} bbc_disc_layout_t;

/* Floppy drives 0 and 1, for images of one side or two (two-sided images
 * interleave the sides track by track), or an HFE or FSD file, which sets its
 * own geometry. The buffer stays the caller's and takes the machine's writes;
 * bbc_machine_take_disc_dirty reports and clears whether it changed (1), or
 * changed after becoming a track image (2). */
int bbc_machine_insert_disc(bbc_machine_t *machine, int drive, uint8_t *data,
                            size_t size, int sides, bbc_disc_layout_t layout,
                            int writable);
void bbc_machine_eject_disc(bbc_machine_t *machine, int drive);
int bbc_machine_take_disc_dirty(bbc_machine_t *machine, int drive);
int bbc_machine_load_system_rom(bbc_machine_t *machine, const uint8_t *data,
                                size_t size);
int bbc_machine_has_system_rom(const bbc_machine_t *machine);
int bbc_machine_key_named(bbc_machine_t *machine, const char *key, int down);
/* Press or release a key now, by its internal key number: row << 4 |
 * column in the keyboard matrix. A release comes no sooner than two
 * keyboard scans after the press, and events keep their order. */
int bbc_machine_key(bbc_machine_t *machine, int ikn, int down);
int bbc_machine_type_text(bbc_machine_t *machine, const char *text);
/* 1 while queued key presses and releases are still to be delivered. */
int bbc_machine_keys_pending(const bbc_machine_t *machine);
/* Whether the matrix has the key (by internal key number) down now. */
/* The internal key number for a key name such as "a", or -1. */
int bbc_machine_key_number(const char *name);
int bbc_machine_key_down(const bbc_machine_t *machine, int ikn);
/* Disc controller commands accepted since the last reset. */
uint32_t bbc_machine_disc_commands(const bbc_machine_t *machine);
/* The image in a floppy drive, or NULL when it is empty; adfs is set for a
 * double density (ADFS) image. */
const uint8_t *bbc_machine_disc_image(const bbc_machine_t *machine, int drive,
                                      size_t *size, int *adfs);
/* The first two sectors of the disc in a drive, whatever its format: 1 and
 * head filled, 0 for an empty drive, -1 if the disc has no such sectors. */
int bbc_machine_disc_head(const bbc_machine_t *machine, int drive,
                          uint8_t head[512], int *adfs);
/* Room for a sector image in the drive to become a track image in when a
 * write gives it a track it cannot hold: disc_hfe_size bytes of the track
 * count of the image. bbc_machine_take_disc_dirty then returns 2, and
 * bbc_machine_disc_image is the new file to save. */
void bbc_machine_set_disc_spare(bbc_machine_t *machine, int drive,
                                uint8_t *buf, size_t cap);

void bbc_machine_reset(bbc_machine_t *machine, bbc_machine_reset_t kind);
void bbc_machine_run_cycles(bbc_machine_t *machine, uint64_t cycles);
void bbc_machine_run_field(bbc_machine_t *machine);
uint64_t bbc_machine_cycles(const bbc_machine_t *machine);
/* CPU ticks per hardware cycle: 1 is off, 2 and up run the CPU faster while
 * video, timers, sound and the 50 Hz field stay at real time. */
void bbc_machine_set_overclock(bbc_machine_t *machine, unsigned ratio);
unsigned bbc_machine_overclock(const bbc_machine_t *machine);
uint64_t bbc_machine_cpu_ticks(const bbc_machine_t *machine);

void bbc_machine_set_serial_line(bbc_machine_t *machine, bbc_serial_line_t line,
                                 int asserted);
void bbc_machine_serial_rx(bbc_machine_t *machine, const uint8_t *data,
                           size_t size);
void bbc_machine_set_printer_ack(bbc_machine_t *machine, int enabled);
void bbc_machine_via_pin(bbc_machine_t *machine, bbc_via_pin_t pin, int high);

/* SAA5050 character ROM (960 bytes) for MODE 7 pictures. */
int bbc_machine_set_teletext_font(bbc_machine_t *machine, const uint8_t *data,
                                  size_t size);
/* Draw the current field. */
void bbc_machine_render(const bbc_machine_t *machine, bbc_frame_t *frame);
uint32_t bbc_machine_field_count(const bbc_machine_t *machine);

void bbc_machine_text_snapshot(const bbc_machine_t *machine, char *out,
                               size_t cap);
int bbc_machine_text_contains(const bbc_machine_t *machine,
                              const char *text);
/* Sound output, mono signed 16-bit at 48 kHz, 960 samples a field. The
 * machine keeps the newest 8192 samples; this moves up to 'cap' of the
 * oldest to 'out' and returns how many. */
size_t bbc_machine_take_audio(bbc_machine_t *machine, int16_t *out,
                              size_t cap);
int bbc_machine_cassette_motor(const bbc_machine_t *machine);
/* The front panel state (acorn_status.h), read without side effects. */
void bbc_machine_status(const bbc_machine_t *machine, acorn_status_t *out);
/* Cassette output edges since the last motor-on, in 16 MHz ticks from that
 * edge, with the level at motor-on and the elapsed ticks. Empty if the
 * motor has not been on. */
const uint64_t *bbc_machine_tape_output(const bbc_machine_t *machine,
                                       size_t *count, int *initial_level,
                                       uint64_t *duration_ticks);
const uint8_t *bbc_machine_serial_tx(const bbc_machine_t *machine,
                                     size_t *size_out);
const uint8_t *bbc_machine_printer_bytes(const bbc_machine_t *machine,
                                         size_t *size_out);
size_t bbc_machine_printer_strobes(const bbc_machine_t *machine);
/* Attach a user-port device, or detach with NULL. */
void bbc_machine_set_user_port(bbc_machine_t *machine,
                               const bbc_user_port_t *device);
/* Put an SD card holding BEEB.MMB (the caller's backing store, which must
 * outlive the attachment) on the user port, as MMFS expects it: PB0 MOSI,
 * PB1 and CB1 the clock, CB2 MISO. A cold reset powers the card down. */
int bbc_machine_attach_mmb(bbc_machine_t *machine,
                           const mmc_backing_t *backing, int writable);
void bbc_machine_detach_mmb(bbc_machine_t *machine);
/* An AMX mouse on the user port. Attaching fails (-1) while a card is on
 * the port. Movement is in mouse counts, positive right and down; buttons
 * are the BBC_AMX_BTN_* mask. */
int bbc_machine_attach_amx(bbc_machine_t *machine);
void bbc_machine_detach_amx(bbc_machine_t *machine);
int bbc_machine_amx_attached(const bbc_machine_t *machine);
void bbc_machine_amx_move(bbc_machine_t *machine, int dx, int dy);
unsigned bbc_machine_amx_held(const bbc_machine_t *machine);
void bbc_machine_amx_buttons(bbc_machine_t *machine, unsigned mask);
uint8_t bbc_machine_peek_memory(const bbc_machine_t *machine, uint16_t addr);
/* Memory access by space (acorn_space.h). Return 0, or -1 when the space,
 * bank or range does not exist. Writes to a ROM slot succeed only for RAM
 * slots; the CPU space writes through the normal bus path. */
int bbc_machine_peek(const bbc_machine_t *machine, acorn_space_t space,
                     int bank, uint32_t addr, uint8_t *out, size_t len);
int bbc_machine_poke(bbc_machine_t *machine, acorn_space_t space, int bank,
                     uint32_t addr, const uint8_t *in, size_t len);
/* The debugger. Enabling allocates its tables; with none armed the machine
 * runs its ordinary loop. */
acorn_debug_t *bbc_machine_debug_enable(bbc_machine_t *machine);
void bbc_machine_debug_disable(bbc_machine_t *machine);
/* The VIAs, CRTC, video ULA and paging registers, at most ACORN_HW_MAX.
 * Reads have no side effects. Returns how many were written. */
int bbc_machine_hw_state(const bbc_machine_t *machine, acorn_hw_reg_t *out);
/* Write a CPU register (ACORN_REG_*) while the machine is stopped before an
 * instruction. Returns 0, or -1 for an unknown register. */
int bbc_machine_set_reg(bbc_machine_t *machine, int reg, uint16_t value);
/* The registers and memory view at the instruction the machine stopped before. */
void bbc_machine_debug_context(const bbc_machine_t *machine,
                                acorn_debug_ctx_t *ctx);
acorn_debug_t *bbc_machine_debug(const bbc_machine_t *machine);
/* Run up to cycles bus cycles with the debug loop, stopping before the
 * instruction a breakpoint, watch, step count, pause request or jam names.
 * Returns the cycles run; stop->reason is ACORN_STOP_NONE when all ran. The
 * next call resumes where this one stopped, so a field can be run in parts. */
uint64_t bbc_machine_run_debug(bbc_machine_t *machine, uint64_t cycles,
                               acorn_stop_t *stop);
uint16_t bbc_machine_pc(const bbc_machine_t *machine);
/* 1 once the CPU has executed a jam opcode and stopped for good. */
int bbc_machine_jammed(const bbc_machine_t *machine);
/* Commands the 8271 has been given and does not carry out; the last one's
 * code goes to *last when it is not NULL. */
unsigned bbc_machine_fdc_unhandled(const bbc_machine_t *machine, uint8_t *last);
uint8_t bbc_machine_s(const bbc_machine_t *machine);

#endif
