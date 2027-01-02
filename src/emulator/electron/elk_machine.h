#ifndef ELK_MACHINE_H
#define ELK_MACHINE_H

/* The Acorn Electron: a 6502 at 2 MHz, 32 KB of RAM shared with the ULA, the
 * OS and BASIC ROMs and 16 sideways ROM slots. The ULA stretches and holds
 * the CPU's bus cycles (elk_timing.h), draws the display, makes the single
 * channel of sound and reads the keyboard through ROM address space.
 *
 * One tick is a 2 MHz cycle; a scan line is 128 ticks and a field is 312
 * lines, 39936 ticks, about 50.08 Hz. */

#include <stddef.h>
#include <stdint.h>

#include "acorn_debug.h"
#include "acorn_status.h"
#include "bus1m.h"
#include "tube_run.h"
#include "bbc_machine.h"
#include "bbc_video.h"
#include "elk_exp.h"
#include "elk_keys.h"

#define ELK_ROM_SIZE 16384u
#define ELK_SYSTEM_ROM_SIZE (2u * ELK_ROM_SIZE)
#define ELK_SLOT_COUNT 16
#define ELK_FIELD_CYCLES 39936u
#define ELK_TEXT_COLS 80
#define ELK_TEXT_ROWS 32

/* Machine key numbers are 4 * column + row of the keyboard matrix (see
 * elk_keys.h); ELK_KEY_BREAK resets the machine. */

typedef struct elk_machine elk_machine_t;

elk_machine_t *elk_machine_create(void);
void elk_machine_destroy(elk_machine_t *machine);

void elk_machine_reset(elk_machine_t *machine, bbc_machine_reset_t kind);
void elk_machine_run_cycles(elk_machine_t *machine, uint64_t cycles);
void elk_machine_run_field(elk_machine_t *machine);
uint64_t elk_machine_cycles(const elk_machine_t *machine);

/* Fit a second processor on the AP5's Tube connector. The machine owns it.
 * It answers only while the AP5 is fitted. */
void elk_machine_set_tube(elk_machine_t *machine, tube_t *tube);

/* Take ownership of the 1 MHz bus devices behind the AP5 (BUS1M_AP5_NARROW). */
void elk_machine_set_bus(elk_machine_t *machine, bus1m_t *bus);
bus1m_t *elk_machine_bus(const elk_machine_t *machine);
tube_t *elk_machine_tube(const elk_machine_t *machine);
uint32_t elk_machine_field_count(const elk_machine_t *machine);
void elk_machine_render(const elk_machine_t *machine, bbc_frame_t *frame);
size_t elk_machine_take_audio(elk_machine_t *machine, int16_t *out, size_t cap);

/* A 16 KB image is the OS; a 32 KB image is BASIC then the OS, as the MAME
 * os_basic set is laid out. */
int elk_machine_load_system_rom(elk_machine_t *machine, const uint8_t *data,
                                size_t size);
int elk_machine_has_system_rom(const elk_machine_t *machine);
int elk_machine_set_slot_rom(elk_machine_t *machine, int slot,
                             const uint8_t *data, size_t size);
void elk_machine_set_slot_ram(elk_machine_t *machine, int slot);
/* A locked RAM bank reads as RAM and ignores writes. */
void elk_machine_set_slot_lock(elk_machine_t *machine, int slot, int locked);
/* Whether a sideways RAM bank is write protected. */
int elk_machine_slot_locked(const elk_machine_t *machine, int slot);
/* A ROM bank whose RAM starts at offset 'from' and runs to the top; the ROM
 * below it is not written. An empty bank is made a blank ROM first. */
void elk_machine_set_top_ram(elk_machine_t *machine, int slot, unsigned from);
/* A battery-backed bank keeps its contents over a cold reset. */
void elk_machine_set_slot_nv(elk_machine_t *machine, int slot, int nv);
/* An ABR cartridge in socket 0 or 1 whose banks start at first_slot: its
 * lock registers at &FCDC to &FCDF act on them. */
void elk_machine_set_abr(elk_machine_t *machine, int socket, int first_slot);
/* An AQR cartridge in socket 0 or 1, its banks first_slot and the next
 * already fitted as RAM. */
int elk_machine_set_aqr(elk_machine_t *machine, int socket, int first_slot);
/* Battery-backed banks, as bbc_machine_nv_read and _write. */
uint16_t elk_machine_nv_banks(const elk_machine_t *machine);
size_t elk_machine_nv_read(const elk_machine_t *machine, uint8_t *out,
                           size_t cap);
int elk_machine_nv_write(elk_machine_t *machine, const uint8_t *data,
                         size_t size);

/* Fit expansion boards: a mask of ELK_EXP_* flags. */
void elk_machine_set_expansions(elk_machine_t *machine, unsigned flags);
/* Fit an SD interface on the edge connector (an elk_sd_kind_t); card images
 * attach through elk_machine_attach_mmb. */
void elk_machine_set_sd(elk_machine_t *machine, int kind);

/* The SD card on the AP5 user port; the AP5 must be fitted to use it. */
int elk_machine_attach_mmb(elk_machine_t *machine,
                           const mmc_backing_t *backing, int writable);
void elk_machine_detach_mmb(elk_machine_t *machine);

/* Turbo boards. All of them give the CPU RAM that runs at 2 MHz and that the
 * ULA does not see, so a screen cannot live in the shadowed range.
 *   Slogger Master RAM Board: option 0 normal (transparent), 1 turbo (static
 *     RAM over &0000 to &1FFF), 2 64K shadow (static RAM over all of &0000 to
 *     &7FFF except while the MOS runs). The CPU maps the board with a write
 *     to &FC7F, bit 7 clear.
 *   OSTC: option non-zero when the switch is on; static RAM over &0000 to
 *     &2FFF.
 * Unrestricted 2 MHz is not real hardware: all RAM is fast and never held
 * off, whatever the board. */
typedef enum
{
    ELK_BOARD_NONE = 0,
    ELK_BOARD_MRB,
    ELK_BOARD_OSTC
} elk_board_t;

void elk_machine_set_board(elk_machine_t *machine, elk_board_t board,
                           int option);
/* CPU ticks per hardware cycle: 1 is off. Independent of the turbo boards
 * above, which change the memory the CPU sees, not the CPU rate. */
void elk_machine_set_overclock(elk_machine_t *machine, unsigned ratio);
unsigned elk_machine_overclock(const elk_machine_t *machine);
uint64_t elk_machine_cpu_ticks(const elk_machine_t *machine);
void elk_machine_set_unrestricted(elk_machine_t *machine, int on);
/* Model the matrix ghost keys: three keys at the corners of a rectangle make
 * the fourth read as down. Off by default. */
void elk_machine_set_key_ghosting(elk_machine_t *machine, int on);

/* Plus 3 drives. The image buffer belongs to the caller. */
int elk_machine_insert_disc(elk_machine_t *machine, int drive, uint8_t *data,
                            size_t size, int sides, bbc_disc_layout_t layout,
                            int writable);
void elk_machine_eject_disc(elk_machine_t *machine, int drive);
int elk_machine_take_disc_dirty(elk_machine_t *machine, int drive);

/* Plus 1: cartridge sockets 0 (rear) and 1 (front) take a 16 KB or 32 KB
 * ROM image, as sideways ROM slots 0 and 1, or 2 and 3. A 16 KB image shows
 * in both slots of its socket. Joystick channels 0 to 3 are X and Y of the
 * two sticks, 0 to 255 with 128 at the centre. Bytes sent to the printer
 * port are collected. */
int elk_machine_set_cartridge(elk_machine_t *machine, int socket,
                              const uint8_t *data, size_t size);
void elk_machine_set_stick(elk_machine_t *machine, int port,
                           const joy_stick_t *stick);
const uint8_t *elk_machine_printer_bytes(const elk_machine_t *machine,
                                         size_t *size);
size_t elk_machine_printer_strobes(const elk_machine_t *machine);

int elk_machine_key(elk_machine_t *machine, int key, int down);
int elk_machine_key_named(elk_machine_t *machine, const char *name, int down);
int elk_machine_type_text(elk_machine_t *machine, const char *text);
int elk_machine_keys_pending(const elk_machine_t *machine);
/* The key number for a key name such as "a", or -1. */
int elk_machine_key_number(const char *name);
int elk_machine_key_down(const elk_machine_t *machine, int key);
uint32_t elk_machine_disc_commands(const elk_machine_t *machine);
const uint8_t *elk_machine_disc_image(const elk_machine_t *machine, int drive,
                                      size_t *size, int *adfs);
int elk_machine_disc_head(const elk_machine_t *machine, int drive,
                          uint8_t head[512], int *adfs);
void elk_machine_set_disc_spare(elk_machine_t *machine, int drive, uint8_t *buf,
                                size_t cap);

/* Cassette: a tape image (tape_src.h), the motor relay
 * and the output recorded since the last motor-on edge (16 MHz units). */
int elk_machine_load_tape(elk_machine_t *machine, const uint8_t *data,
                          size_t size, char *err, size_t errcap);
void elk_machine_set_tape(elk_machine_t *machine, tape_src_t *src);
void elk_machine_tape_rewind(elk_machine_t *machine);
const uint8_t *elk_machine_tape_saved(const elk_machine_t *machine,
                                      size_t *len);
void elk_machine_tape_saved_done(elk_machine_t *machine);
const tape_src_t *elk_machine_tape(const elk_machine_t *machine);
int elk_machine_cassette_motor(const elk_machine_t *machine);
const uint64_t *elk_machine_tape_output(const elk_machine_t *machine,
                                        size_t *count, int *initial_level,
                                        uint64_t *duration_ticks);

/* Caps lock LED. */
int elk_machine_caps_led(const elk_machine_t *machine);
/* The front panel state (acorn_status.h), read without side effects. */
void elk_machine_status(const elk_machine_t *machine, acorn_status_t *out);

void elk_machine_text_snapshot(const elk_machine_t *machine, char *out,
                               size_t cap);
int elk_machine_text_contains(const elk_machine_t *machine, const char *text);

uint8_t elk_machine_peek_memory(const elk_machine_t *machine, uint16_t addr);
int elk_machine_peek(const elk_machine_t *machine, acorn_space_t space,
                     int bank, uint32_t addr, uint8_t *out, size_t len);
int elk_machine_poke(elk_machine_t *machine, acorn_space_t space, int bank,
                     uint32_t addr, const uint8_t *in, size_t len);
/* The debugger, as for the BBC: with none armed the ordinary loop runs. A
 * stop inside run_field is resumed by the next run_field call. */
acorn_debug_t *elk_machine_debug_enable(elk_machine_t *machine);
void elk_machine_debug_disable(elk_machine_t *machine);
/* The ULA and paging registers, at most ACORN_HW_MAX. Returns how many were
 * written. */
int elk_machine_hw_state(const elk_machine_t *machine, acorn_hw_reg_t *out);
/* Write a CPU register (ACORN_REG_*) while the machine is stopped before an
 * instruction. Returns 0, or -1 for an unknown register. */
int elk_machine_set_reg(elk_machine_t *machine, int reg, uint16_t value);
/* The registers and memory view at the instruction the machine stopped before. */
void elk_machine_debug_context(const elk_machine_t *machine,
                                acorn_debug_ctx_t *ctx);
acorn_debug_t *elk_machine_debug(const elk_machine_t *machine);
uint64_t elk_machine_run_debug(elk_machine_t *machine, uint64_t cycles,
                               acorn_stop_t *stop);
/* Run the rest of the current field. Returns 1 when the field is complete, 0
 * when the debugger stopped it, with stop filled; the next call carries on. */
int elk_machine_run_field_debug(elk_machine_t *machine, acorn_stop_t *stop);
uint16_t elk_machine_pc(const elk_machine_t *machine);
/* 1 once the CPU has executed a jam opcode and stopped for good. */
int elk_machine_jammed(const elk_machine_t *machine);
uint8_t elk_machine_s(const elk_machine_t *machine);

#endif
