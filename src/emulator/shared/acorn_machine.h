#ifndef ACORN_MACHINE_H
#define ACORN_MACHINE_H

/* One handle for the Acorn 8-bit machines, so the scenario runner, the
 * configuration code and the live loop drive a BBC Micro family model or an
 * Electron through the same calls. The calls mirror bbc_machine.h; those that
 * only one family has are reached through acorn_machine_bbc() and
 * acorn_machine_elk(), which return NULL for the other family. A call a
 * machine does not support returns -1 (or does nothing for a void call). */

#include <stddef.h>
#include <stdint.h>

#include "acorn_space.h"
#include "acorn_boot.h"
#include "acorn_status.h"
#include "bbc_machine.h"
#include "bbc_video.h"
#include "elk_machine.h"
#include "mmc_volume.h"

typedef enum
{
    ACORN_BBC = 0,
    ACORN_ELECTRON
} acorn_kind_t;

typedef struct elk_machine elk_machine_t;

typedef struct
{
    acorn_kind_t kind;
    bbc_machine_t *bbc;
    elk_machine_t *elk;
    uint64_t field_left; /* BBC: cycles left of a field the debugger stopped */
    acorn_boot_t boot;
    int boot_key; /* the filing system key held with SHIFT, or -1 */
    uint32_t boot_fields; /* field count the boot has been stepped to */
    mmc_backing_t mmb;    /* the attached MMB, for its boot option */
    int mmb_attached;
} acorn_machine_t;

/* Machine key number that asks for a BREAK instead of a matrix key. */
#define ACORN_KEY_BREAK (-1)

acorn_machine_t *acorn_machine_create(acorn_kind_t kind);
void acorn_machine_destroy(acorn_machine_t *machine);

acorn_kind_t acorn_machine_kind(const acorn_machine_t *machine);
bbc_machine_t *acorn_machine_bbc(acorn_machine_t *machine);
elk_machine_t *acorn_machine_elk(acorn_machine_t *machine);

/* Cycles of the 2 MHz bus clock in one video field. */
uint32_t acorn_machine_field_cycles(const acorn_machine_t *machine);

void acorn_machine_reset(acorn_machine_t *machine, bbc_machine_reset_t kind);
/* BREAK with SHIFT held until the filing system has taken the boot, as
 * SHIFT+BREAK does on the real machines. A key the user holds is left alone.
 * Returns 0, or a refusal code (acorn_boot_reason) when drive 0 is empty or
 * its disc has boot option 0 (drive 0 empty means the MMB, when one is
 * attached, boots through MMFS); the machine is then left as it was. */
int acorn_machine_boot(acorn_machine_t *machine);
/* The same hold with no disc checks and no filing system key. */
void acorn_machine_shift_break(acorn_machine_t *machine);
int acorn_machine_boot_active(const acorn_machine_t *machine);
/* Disc controller commands accepted since the last reset, plus the blocks
 * an attached MMB card has moved. */
uint32_t acorn_machine_disc_commands(const acorn_machine_t *machine);
void acorn_machine_run_cycles(acorn_machine_t *machine, uint64_t cycles);
void acorn_machine_run_field(acorn_machine_t *machine);

/* The debugger tables of whichever machine is behind the handle. Enabling
 * allocates them; nothing runs differently until something is armed. */
acorn_debug_t *acorn_machine_debug_enable(acorn_machine_t *machine);
/* Free the debug table; the machine runs its plain loop again. */
void acorn_machine_debug_disable(acorn_machine_t *machine);
acorn_debug_t *acorn_machine_debug(const acorn_machine_t *machine);
/* Step over a JSR or out of the current routine from where the machine is
 * stopped; see acorn_debug.h. */
void acorn_machine_step_over(acorn_machine_t *machine);
void acorn_machine_step_out(acorn_machine_t *machine);
/* Run up to cycles bus cycles, stopping before an instruction the debugger
 * names. Returns the cycles run; stop->reason says whether it stopped. */
uint64_t acorn_machine_run_debug(acorn_machine_t *machine, uint64_t cycles,
                                 acorn_stop_t *stop);
/* Run the rest of the current field with the debugger's tests. Returns 1
 * when the field is complete, 0 when it stopped (stop says why); the next call
 * carries on from the stop. With nothing armed it is run_field. */
int acorn_machine_run_field_debug(acorn_machine_t *machine, acorn_stop_t *stop);
uint64_t acorn_machine_cycles(const acorn_machine_t *machine);
uint32_t acorn_machine_field_count(const acorn_machine_t *machine);
void acorn_machine_render(const acorn_machine_t *machine, bbc_frame_t *frame);
size_t acorn_machine_take_audio(acorn_machine_t *machine, int16_t *out,
                                size_t cap);
/* The same field as interleaved left and right frames: the machine's sound on
 * both sides plus the 1 MHz bus devices'. Returns the frames written, at most
 * cap. */
size_t acorn_machine_take_audio_stereo(acorn_machine_t *machine, int16_t *lr,
                                       size_t cap);

int acorn_machine_key(acorn_machine_t *machine, int key, int down);
int acorn_machine_key_named(acorn_machine_t *machine, const char *name,
                            int down);
int acorn_machine_type_text(acorn_machine_t *machine, const char *text);
int acorn_machine_keys_pending(const acorn_machine_t *machine);

int acorn_machine_load_system_rom(acorn_machine_t *machine, const uint8_t *data,
                                  size_t size);
int acorn_machine_has_system_rom(const acorn_machine_t *machine);
int acorn_machine_set_slot_rom(acorn_machine_t *machine, int slot,
                               const uint8_t *data, size_t size);
/* Fit a ROM carrier board in a sideways slot (BBC machines only; -1 on the
 * Electron or a size the type does not take). */
int acorn_machine_set_slot_carrier(acorn_machine_t *machine, int slot,
                                   bbc_carrier_type_t type, const uint8_t *data,
                                   size_t size);
void acorn_machine_set_slot_ram(acorn_machine_t *machine, int slot);
void acorn_machine_set_ram_kb(acorn_machine_t *machine, int kb);
/* Fit a Tube (the machine owns it; NULL removes it). On a Master, internal
 * says whether it is the internal or the external one. */
void acorn_machine_set_tube(acorn_machine_t *machine, tube_t *tube, int internal);
tube_t *acorn_machine_tube(const acorn_machine_t *machine);
/* Joystick 0 or 1: the analogue channels and fire buttons of the machine's
 * joystick interface, if it has one. A plain write: no per-cycle work. */
void acorn_machine_set_stick(acorn_machine_t *machine, int port,
                             const joy_stick_t *stick);

/* A mouse on the user port (BBC machines). Attaching returns -1 where the
 * machine has no free user port. Movement is in mouse counts, positive right
 * and down; buttons is a mask of left 1, middle 2, right 4. Both are no-ops
 * without a mouse, and report -1 on the Electron. */
int acorn_machine_set_mouse(acorn_machine_t *machine, int fitted);
int acorn_machine_has_mouse(const acorn_machine_t *machine);
int acorn_machine_mouse_move(acorn_machine_t *machine, int dx, int dy);
int acorn_machine_mouse_buttons(acorn_machine_t *machine, unsigned mask);
unsigned acorn_machine_mouse_held(const acorn_machine_t *machine);

/* The real time clock of a machine that has one (the Master 128): f is year
 * (2000 to 2099), month, day, hour, minute, second. -1 if there is none, or
 * for out of range fields when setting. */
int acorn_machine_rtc_get(acorn_machine_t *machine, unsigned f[6]);
int acorn_machine_rtc_set(acorn_machine_t *machine, const unsigned f[6]);
/* The same from seconds since 1970 (UTC), as a host clock reports it. */
int acorn_machine_rtc_set_unix(acorn_machine_t *machine, uint64_t seconds);

/* Fits the 1 MHz bus. The machine owns it once this returns 0; the
 * Electron does not take one yet and returns -1, leaving it with the caller. */
int acorn_machine_set_bus(acorn_machine_t *machine, bus1m_t *bus);
bus1m_t *acorn_machine_bus(const acorn_machine_t *machine);
/* Battery-backed RAM: which banks (a bit mask), and their contents as
 * bbc_machine_nv_read and _write. */
uint16_t acorn_machine_nv_banks(const acorn_machine_t *machine);
size_t acorn_machine_nv_read(const acorn_machine_t *machine, uint8_t *out,
                             size_t cap);
int acorn_machine_nv_write(acorn_machine_t *machine, const uint8_t *data,
                           size_t size);
/* Electron cartridge socket 0 (banks 0, 1) or 1 (banks 2, 3): a 16 or 32 KB
 * ROM image. */
int acorn_machine_set_cartridge(acorn_machine_t *machine, int socket,
                                const uint8_t *data, size_t size);
void acorn_machine_set_abr(acorn_machine_t *machine, int socket, int first_slot);
/* The MasterSD cartridge's SD interface (Master only). */
void acorn_machine_set_mastersd(acorn_machine_t *machine, int on);
/* An AQR cartridge: 16 pages of 16K behind a page register at &FCFC. */
int acorn_machine_set_aqr(acorn_machine_t *machine, int socket, int first_slot);
void acorn_machine_set_main_ram(acorn_machine_t *machine, int latch);
void acorn_machine_set_slot_lock(acorn_machine_t *machine, int slot,
                                 int locked);
void acorn_machine_set_slot_nv(acorn_machine_t *machine, int slot, int nv);

/* Put a tape image (UEF, CSW or a capture; see tape_src.h) in the tape deck,
 * wound to its start; a size of 0 takes the tape out. On failure returns -1
 * with the reason in err, which may be NULL. */
int acorn_machine_load_tape(acorn_machine_t *machine, const uint8_t *data,
                            size_t size, char *err, size_t errcap);
/* Put an opened tape (tape_src_open, or tape_src_open_stream for a WAV that
 * plays from the card) in the deck; NULL takes it out. The machine owns it. */
void acorn_machine_load_tape_src(acorn_machine_t *machine, tape_src_t *src);
void acorn_machine_tape_rewind(acorn_machine_t *machine);

/* What a program sent to the cassette port, as UEF chunks (tape_write.h):
 * available once the motor has stopped, NULL while nothing is waiting. The
 * caller stores the chunks, then calls saved_done. */
const uint8_t *acorn_machine_tape_saved(const acorn_machine_t *machine,
                                        size_t *len);
void acorn_machine_tape_saved_done(acorn_machine_t *machine);

/* UEF chunk ids the tape in the deck uses that were skipped, one entry per
 * id; returns 0 past the last. */
int acorn_machine_tape_note(const acorn_machine_t *machine, unsigned index,
                            unsigned *chunk_id);

/* Where the tape is: 16 MHz ticks played and in all, and the data block
 * counter (UEF only). Returns 0 when no tape is in. */
typedef struct
{
    uint64_t ticks;
    uint64_t total_ticks;
    unsigned block;
    unsigned blocks;
} acorn_tape_position_t;
int acorn_machine_tape_position(const acorn_machine_t *machine,
                                acorn_tape_position_t *out);
int acorn_machine_cassette_motor(const acorn_machine_t *machine);
/* Hardware registers as "group.name" values: sysvia, uservia, crtc, ula and
 * paging. `group` limits them to one of via, crtc, ula or paging; NULL gives
 * all. Returns how many were written, at most ACORN_HW_MAX. No side effects. */
int acorn_machine_hw_state(const acorn_machine_t *machine, const char *group,
                           acorn_hw_reg_t *out);
/* The front panel state: LEDs, tape, drives, SD card. No side effects. */
void acorn_machine_status(const acorn_machine_t *machine, acorn_status_t *out);
const uint64_t *acorn_machine_tape_output(const acorn_machine_t *machine,
                                          size_t *count, int *initial_level,
                                          uint64_t *duration_ticks);

int acorn_machine_insert_disc(acorn_machine_t *machine, int drive,
                              uint8_t *data, size_t size, int sides,
                              bbc_disc_layout_t layout, int writable);
void acorn_machine_eject_disc(acorn_machine_t *machine, int drive);
/* 0 if the disc was not written since the last call, 1 if it was, 2 if it
 * was after becoming a track image (see acorn_machine_set_disc_spare): save
 * acorn_machine_disc_image as a new .hfe file. */
int acorn_machine_take_disc_dirty(acorn_machine_t *machine, int drive);
/* Room (disc_hfe_size bytes of the disc) for a sector image in the drive to
 * become a track image in, when a write gives it a track it cannot hold. */
void acorn_machine_set_disc_spare(acorn_machine_t *machine, int drive,
                                  uint8_t *buf, size_t cap);
/* Bytes of spare buffer to give a sector image of that layout (an 80 track
 * disc as an HFE file). */
size_t acorn_machine_disc_spare_size(bbc_disc_layout_t layout, int sides);
/* The image in a drive, or NULL, and its size. */
const uint8_t *acorn_machine_disc_image(const acorn_machine_t *machine,
                                        int drive, size_t *size);

/* Fit Electron expansion boards (ELK_EXP_* flags); ignored on the BBC. */
void acorn_machine_set_expansions(acorn_machine_t *machine, unsigned flags);

/* Overclock: the 6502 makes 'ratio' ticks per hardware cycle (0 or 1 is off,
 * 2, 4, 8, ACORN_OVERCLOCK_MAX) while video, timers and sound keep real time.
 * A reset keeps it. The getter returns the ratio in effect. */
#define ACORN_OVERCLOCK_MAX 255u
void acorn_machine_set_overclock(acorn_machine_t *machine, unsigned ratio);
unsigned acorn_machine_overclock(const acorn_machine_t *machine);
/* CPU ticks made while overclocked, hardware cycles included. */
uint64_t acorn_machine_cpu_ticks(const acorn_machine_t *machine);

/* Electron turbo boards (elk_machine.h); ignored on the BBC. */
void acorn_machine_set_board(acorn_machine_t *machine, elk_board_t board,
                             int option);
void acorn_machine_set_unrestricted(acorn_machine_t *machine, int on);
/* Model the keyboard matrix ghost keys on either machine. Off by default. */
void acorn_machine_set_key_ghosting(acorn_machine_t *machine, int on);
/* A ROM bank with RAM from offset 'from' up (Electron only). */
void acorn_machine_set_top_ram(acorn_machine_t *machine, int slot,
                               unsigned from);
/* An SD interface on the Electron's edge connector (elk_sd_kind_t). */
void acorn_machine_set_sd(acorn_machine_t *machine, int kind);

/* Printer port bytes and strobes: the BBC's user port or the Plus 1. */
const uint8_t *acorn_machine_printer_bytes(acorn_machine_t *machine,
                                           size_t *size);
size_t acorn_machine_printer_strobes(acorn_machine_t *machine);

int acorn_machine_attach_mmb(acorn_machine_t *machine,
                             const mmc_backing_t *backing, int writable);
void acorn_machine_detach_mmb(acorn_machine_t *machine);

void acorn_machine_text_snapshot(const acorn_machine_t *machine, char *out,
                                 size_t cap);
int acorn_machine_text_contains(const acorn_machine_t *machine,
                                const char *text);
uint8_t acorn_machine_peek_memory(const acorn_machine_t *machine,
                                  uint16_t addr);
/* Read or write a run of bytes in one memory space (acorn_space.h). Returns 0,
 * or -1 for a space, bank or range the machine does not have. The CPU space
 * is the view acorn_machine_peek_memory gives; its writes take the bus path. */
int acorn_machine_peek(const acorn_machine_t *machine, acorn_space_t space,
                       int bank, uint32_t addr, uint8_t *out, size_t len);
int acorn_machine_poke(acorn_machine_t *machine, acorn_space_t space,
                       int bank, uint32_t addr, const uint8_t *in, size_t len);
uint16_t acorn_machine_pc(const acorn_machine_t *machine);
/* 1 once the CPU has executed a jam opcode and stopped for good. */
int acorn_machine_jammed(const acorn_machine_t *machine);
/* Disc controller commands the machine was given and does not carry out; the
 * last one's code goes to *last when it is not NULL. 0 on the Electron. */
unsigned acorn_machine_fdc_unhandled(const acorn_machine_t *machine,
                                     uint8_t *last);
/* Write a CPU register (ACORN_REG_*) while the machine is stopped. */
int acorn_machine_set_reg(acorn_machine_t *machine, int reg, uint16_t value);
/* The CPU registers, and the sideways slot paged at &8000. */
void acorn_machine_regs(const acorn_machine_t *machine,
                        acorn_debug_ctx_t *regs);
uint8_t acorn_machine_s(const acorn_machine_t *machine);

#endif
