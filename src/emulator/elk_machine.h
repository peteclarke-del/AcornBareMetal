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

/* Fit expansion boards: a mask of ELK_EXP_* flags. */
void elk_machine_set_expansions(elk_machine_t *machine, unsigned flags);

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
void elk_machine_set_joystick(elk_machine_t *machine, int channel, int value);
void elk_machine_set_fire(elk_machine_t *machine, int stick, int pressed);
const uint8_t *elk_machine_printer_bytes(const elk_machine_t *machine,
                                         size_t *size);
size_t elk_machine_printer_strobes(const elk_machine_t *machine);

int elk_machine_key(elk_machine_t *machine, int key, int down);
int elk_machine_key_named(elk_machine_t *machine, const char *name, int down);
int elk_machine_type_text(elk_machine_t *machine, const char *text);
int elk_machine_keys_pending(const elk_machine_t *machine);

/* Caps lock LED. */
int elk_machine_caps_led(const elk_machine_t *machine);

void elk_machine_text_snapshot(const elk_machine_t *machine, char *out,
                               size_t cap);
int elk_machine_text_contains(const elk_machine_t *machine, const char *text);

uint8_t elk_machine_peek_memory(const elk_machine_t *machine, uint16_t addr);
uint16_t elk_machine_pc(const elk_machine_t *machine);
uint8_t elk_machine_s(const elk_machine_t *machine);

#endif
