#include "acorn_machine.h"

#include "elk_machine.h"

#include <stdlib.h>

#define BBC_ONLY(m, call, fail) \
    ((m)->kind == ACORN_BBC ? (call) : (fail))
#define EITHER(m, bbc, elk) ((m)->kind == ACORN_BBC ? (bbc) : (elk))

acorn_machine_t *acorn_machine_create(acorn_kind_t kind)
{
    acorn_machine_t *m = calloc(1, sizeof(*m));

    if (m == NULL)
    {
        return NULL;
    }
    m->kind = kind;
    if (kind == ACORN_BBC)
    {
        m->bbc = bbc_machine_create();
        if (m->bbc != NULL)
        {
            return m;
        }
    }
    else
    {
        m->elk = elk_machine_create();
        if (m->elk != NULL)
        {
            return m;
        }
    }
    free(m);
    return NULL;
}

void acorn_machine_destroy(acorn_machine_t *m)
{
    if (m == NULL)
    {
        return;
    }
    bbc_machine_destroy(m->bbc);
    elk_machine_destroy(m->elk);
    free(m);
}

acorn_kind_t acorn_machine_kind(const acorn_machine_t *m)
{
    return m->kind;
}

bbc_machine_t *acorn_machine_bbc(acorn_machine_t *m)
{
    return m->kind == ACORN_BBC ? m->bbc : NULL;
}

elk_machine_t *acorn_machine_elk(acorn_machine_t *m)
{
    return m->kind == ACORN_ELECTRON ? m->elk : NULL;
}

uint32_t acorn_machine_field_cycles(const acorn_machine_t *m)
{
    return m->kind == ACORN_BBC ? BBC_MACHINE_FIELD_CYCLES : ELK_FIELD_CYCLES;
}

void acorn_machine_reset(acorn_machine_t *m, bbc_machine_reset_t kind)
{
    m->field_left = 0;
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_reset(m->bbc, kind);
    }
    else
    {
        elk_machine_reset(m->elk, kind);
    }
}

void acorn_machine_run_cycles(acorn_machine_t *m, uint64_t cycles)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_run_cycles(m->bbc, cycles);
    }
    else
    {
        elk_machine_run_cycles(m->elk, cycles);
    }
}

void acorn_machine_run_field(acorn_machine_t *m)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_run_field(m->bbc);
    }
    else
    {
        elk_machine_run_field(m->elk);
    }
}

acorn_debug_t *acorn_machine_debug_enable(acorn_machine_t *m)
{
    return EITHER(m, bbc_machine_debug_enable(m->bbc),
                  elk_machine_debug_enable(m->elk));
}

acorn_debug_t *acorn_machine_debug(const acorn_machine_t *m)
{
    return EITHER(m, bbc_machine_debug(m->bbc), elk_machine_debug(m->elk));
}

void acorn_machine_step_over(acorn_machine_t *m)
{
    acorn_debug_ctx_t ctx;
    acorn_debug_t *d = acorn_machine_debug(m);

    if (d != NULL)
    {
        EITHER(m, bbc_machine_debug_context(m->bbc, &ctx),
               elk_machine_debug_context(m->elk, &ctx));
        acorn_debug_step_over(d, &ctx);
    }
}

void acorn_machine_step_out(acorn_machine_t *m)
{
    acorn_debug_ctx_t ctx;
    acorn_debug_t *d = acorn_machine_debug(m);

    if (d != NULL)
    {
        EITHER(m, bbc_machine_debug_context(m->bbc, &ctx),
               elk_machine_debug_context(m->elk, &ctx));
        acorn_debug_step_out(d, &ctx);
    }
}

int acorn_machine_run_field_debug(acorn_machine_t *m, acorn_stop_t *stop)
{
    uint64_t left;
    uint64_t ran;
    acorn_debug_t *d = acorn_machine_debug(m);

    if (stop != NULL)
    {
        stop->reason = ACORN_STOP_NONE;
    }
    if (m->kind == ACORN_ELECTRON)
    {
        return elk_machine_run_field_debug(m->elk, stop);
    }
    if (d == NULL || (!acorn_debug_armed(d) && m->field_left == 0))
    {
        bbc_machine_run_field(m->bbc);
        return 1;
    }
    left = m->field_left != 0 ? m->field_left : BBC_MACHINE_FIELD_CYCLES;
    ran = bbc_machine_run_debug(m->bbc, left, stop);
    if (ran < left)
    {
        m->field_left = left - ran;
        return 0;
    }
    m->field_left = 0;
    return 1;
}

uint64_t acorn_machine_run_debug(acorn_machine_t *m, uint64_t cycles,
                                 acorn_stop_t *stop)
{
    return EITHER(m, bbc_machine_run_debug(m->bbc, cycles, stop),
                  elk_machine_run_debug(m->elk, cycles, stop));
}

uint64_t acorn_machine_cycles(const acorn_machine_t *m)
{
    return EITHER(m, bbc_machine_cycles(m->bbc), elk_machine_cycles(m->elk));
}

uint32_t acorn_machine_field_count(const acorn_machine_t *m)
{
    return EITHER(m, bbc_machine_field_count(m->bbc),
                  elk_machine_field_count(m->elk));
}

void acorn_machine_render(const acorn_machine_t *m, bbc_frame_t *frame)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_render(m->bbc, frame);
    }
    else
    {
        elk_machine_render(m->elk, frame);
    }
}

size_t acorn_machine_take_audio(acorn_machine_t *m, int16_t *out, size_t cap)
{
    return EITHER(m, bbc_machine_take_audio(m->bbc, out, cap),
                  elk_machine_take_audio(m->elk, out, cap));
}

int acorn_machine_key(acorn_machine_t *m, int key, int down)
{
    return EITHER(m, bbc_machine_key(m->bbc, key, down),
                  elk_machine_key(m->elk, key, down));
}

int acorn_machine_key_named(acorn_machine_t *m, const char *name, int down)
{
    return EITHER(m, bbc_machine_key_named(m->bbc, name, down),
                  elk_machine_key_named(m->elk, name, down));
}

int acorn_machine_type_text(acorn_machine_t *m, const char *text)
{
    return EITHER(m, bbc_machine_type_text(m->bbc, text),
                  elk_machine_type_text(m->elk, text));
}

int acorn_machine_keys_pending(const acorn_machine_t *m)
{
    return EITHER(m, bbc_machine_keys_pending(m->bbc),
                  elk_machine_keys_pending(m->elk));
}

int acorn_machine_load_system_rom(acorn_machine_t *m, const uint8_t *data,
                                  size_t size)
{
    return EITHER(m, bbc_machine_load_system_rom(m->bbc, data, size),
                  elk_machine_load_system_rom(m->elk, data, size));
}

int acorn_machine_has_system_rom(const acorn_machine_t *m)
{
    return EITHER(m, bbc_machine_has_system_rom(m->bbc),
                  elk_machine_has_system_rom(m->elk));
}

int acorn_machine_set_slot_rom(acorn_machine_t *m, int slot,
                               const uint8_t *data, size_t size)
{
    return EITHER(m, bbc_machine_set_slot_rom(m->bbc, slot, data, size),
                  elk_machine_set_slot_rom(m->elk, slot, data, size));
}

void acorn_machine_set_slot_ram(acorn_machine_t *m, int slot)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_slot_ram(m->bbc, slot);
    }
    else
    {
        elk_machine_set_slot_ram(m->elk, slot);
    }
}

void acorn_machine_set_ram_kb(acorn_machine_t *m, int kb)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_ram_kb(m->bbc, kb);
    }
}

void acorn_machine_set_tube(acorn_machine_t *m, tube_t *tube, int internal)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_tube(m->bbc, tube, internal);
    }
    else
    {
        elk_machine_set_tube(m->elk, tube);
    }
}

void acorn_machine_set_stick(acorn_machine_t *m, int port,
                             const joy_stick_t *stick)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_stick(m->bbc, port, stick);
    }
    else
    {
        elk_machine_set_stick(m->elk, port, stick);
    }
}

bus1m_t *acorn_machine_bus(const acorn_machine_t *m)
{
    return m->kind == ACORN_BBC ? bbc_machine_bus(m->bbc)
                                : elk_machine_bus(m->elk);
}

size_t acorn_machine_take_audio_stereo(acorn_machine_t *m, int16_t *lr,
                                       size_t cap)
{
    int16_t mono[BUS1M_AUDIO_CHUNK];
    bus1m_t *bus = acorn_machine_bus(m);
    size_t n = cap < (size_t)BUS1M_AUDIO_CHUNK ? cap : (size_t)BUS1M_AUDIO_CHUNK;

    n = acorn_machine_take_audio(m, mono, n);
    if (bus == NULL || !bus1m_has_audio(bus))
    {
        /* Nothing to add: the machine's mono sound on both sides. */
        for (size_t i = 0; i < n; i++)
        {
            lr[2 * i] = lr[2 * i + 1] = mono[i];
        }
        return n;
    }
    return bus1m_audio_mix(bus, mono, n, lr, 2 * cap);
}

int acorn_machine_set_bus(acorn_machine_t *m, bus1m_t *bus)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_bus(m->bbc, bus);
    }
    else
    {
        elk_machine_set_bus(m->elk, bus);
    }
    return 0;
}

tube_t *acorn_machine_tube(const acorn_machine_t *m)
{
    return m->kind == ACORN_BBC ? bbc_machine_tube(m->bbc)
                                : elk_machine_tube(m->elk);
}

uint16_t acorn_machine_nv_banks(const acorn_machine_t *m)
{
    return m->kind == ACORN_BBC ? bbc_machine_nv_banks(m->bbc)
                                : elk_machine_nv_banks(m->elk);
}

size_t acorn_machine_nv_read(const acorn_machine_t *m, uint8_t *out,
                             size_t cap)
{
    return m->kind == ACORN_BBC ? bbc_machine_nv_read(m->bbc, out, cap)
                                : elk_machine_nv_read(m->elk, out, cap);
}

int acorn_machine_nv_write(acorn_machine_t *m, const uint8_t *data, size_t size)
{
    return m->kind == ACORN_BBC ? bbc_machine_nv_write(m->bbc, data, size)
                                : elk_machine_nv_write(m->elk, data, size);
}

int acorn_machine_set_cartridge(acorn_machine_t *m, int socket,
                                const uint8_t *data, size_t size)
{
    return m->kind == ACORN_ELECTRON
               ? elk_machine_set_cartridge(m->elk, socket, data, size)
               : -1;
}

void acorn_machine_set_mastersd(acorn_machine_t *m, int on)
{
    if (m->kind != ACORN_ELECTRON)
    {
        bbc_machine_set_mastersd(m->bbc, on);
    }
}

void acorn_machine_set_abr(acorn_machine_t *m, int socket, int first_slot)
{
    if (m->kind == ACORN_ELECTRON)
    {
        elk_machine_set_abr(m->elk, socket, first_slot);
    }
    else
    {
        bbc_machine_set_abr(m->bbc, socket, first_slot);
    }
}

int acorn_machine_set_aqr(acorn_machine_t *m, int socket, int first_slot)
{
    return m->kind == ACORN_ELECTRON
               ? elk_machine_set_aqr(m->elk, socket, first_slot)
               : bbc_machine_set_aqr(m->bbc, socket, first_slot);
}

void acorn_machine_set_main_ram(acorn_machine_t *m, int latch)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_main_ram(m->bbc, (bbc_xram_latch_t)latch);
    }
}

void acorn_machine_set_slot_lock(acorn_machine_t *m, int slot, int locked)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_slot_lock(m->bbc, slot, locked);
    }
    else
    {
        elk_machine_set_slot_lock(m->elk, slot, locked);
    }
}

void acorn_machine_set_slot_nv(acorn_machine_t *m, int slot, int nv)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_slot_nv(m->bbc, slot, nv);
    }
    else
    {
        elk_machine_set_slot_nv(m->elk, slot, nv);
    }
}

int acorn_machine_load_tape(acorn_machine_t *m, const uint8_t *data,
                            size_t size, char *err, size_t errcap)
{
    return EITHER(m, bbc_machine_load_tape(m->bbc, data, size, err, errcap),
                  elk_machine_load_tape(m->elk, data, size, err, errcap));
}

void acorn_machine_load_tape_src(acorn_machine_t *m, tape_src_t *src)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_tape(m->bbc, src);
    }
    else
    {
        elk_machine_set_tape(m->elk, src);
    }
}

const uint8_t *acorn_machine_tape_saved(const acorn_machine_t *m, size_t *len)
{
    return EITHER(m, bbc_machine_tape_saved(m->bbc, len),
                  elk_machine_tape_saved(m->elk, len));
}

void acorn_machine_tape_saved_done(acorn_machine_t *m)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_tape_saved_done(m->bbc);
    }
    else
    {
        elk_machine_tape_saved_done(m->elk);
    }
}

void acorn_machine_tape_rewind(acorn_machine_t *m)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_tape_rewind(m->bbc);
    }
    else
    {
        elk_machine_tape_rewind(m->elk);
    }
}

int acorn_machine_tape_note(const acorn_machine_t *m, unsigned index,
                            unsigned *chunk_id)
{
    return tape_src_note(EITHER(m, bbc_machine_tape(m->bbc),
                                elk_machine_tape(m->elk)),
                         index, chunk_id);
}

int acorn_machine_tape_position(const acorn_machine_t *m,
                                acorn_tape_position_t *out)
{
    const tape_src_t *src = EITHER(m, bbc_machine_tape(m->bbc),
                                   elk_machine_tape(m->elk));

    if (src == NULL)
    {
        return 0;
    }
    out->ticks = tape_src_position(src);
    out->total_ticks = tape_src_length(src);
    out->block = tape_src_block(src, &out->blocks);
    return 1;
}

int acorn_machine_cassette_motor(const acorn_machine_t *m)
{
    return EITHER(m, bbc_machine_cassette_motor(m->bbc),
                  elk_machine_cassette_motor(m->elk));
}

void acorn_machine_status(const acorn_machine_t *m, acorn_status_t *out)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_status(m->bbc, out);
    }
    else
    {
        elk_machine_status(m->elk, out);
    }
}

const uint64_t *acorn_machine_tape_output(const acorn_machine_t *m,
                                          size_t *count, int *initial_level,
                                          uint64_t *duration_ticks)
{
    if (m->kind == ACORN_BBC)
    {
        return bbc_machine_tape_output(m->bbc, count, initial_level,
                                       duration_ticks);
    }
    return elk_machine_tape_output(m->elk, count, initial_level,
                                   duration_ticks);
}

int acorn_machine_insert_disc(acorn_machine_t *m, int drive, uint8_t *data,
                              size_t size, int sides, bbc_disc_layout_t layout,
                              int writable)
{
    return EITHER(m, bbc_machine_insert_disc(m->bbc, drive, data, size, sides,
                                             layout, writable),
                  elk_machine_insert_disc(m->elk, drive, data, size, sides,
                                          layout, writable));
}

void acorn_machine_eject_disc(acorn_machine_t *m, int drive)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_eject_disc(m->bbc, drive);
    }
    else
    {
        elk_machine_eject_disc(m->elk, drive);
    }
}

int acorn_machine_take_disc_dirty(acorn_machine_t *m, int drive)
{
    return EITHER(m, bbc_machine_take_disc_dirty(m->bbc, drive),
                  elk_machine_take_disc_dirty(m->elk, drive));
}

int acorn_machine_attach_mmb(acorn_machine_t *m, const mmc_backing_t *backing,
                             int writable)
{
    return EITHER(m, bbc_machine_attach_mmb(m->bbc, backing, writable),
                  elk_machine_attach_mmb(m->elk, backing, writable));
}

void acorn_machine_detach_mmb(acorn_machine_t *m)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_detach_mmb(m->bbc);
    }
    else
    {
        elk_machine_detach_mmb(m->elk);
    }
}

void acorn_machine_text_snapshot(const acorn_machine_t *m, char *out,
                                 size_t cap)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_text_snapshot(m->bbc, out, cap);
    }
    else
    {
        elk_machine_text_snapshot(m->elk, out, cap);
    }
}

int acorn_machine_text_contains(const acorn_machine_t *m, const char *text)
{
    return EITHER(m, bbc_machine_text_contains(m->bbc, text),
                  elk_machine_text_contains(m->elk, text));
}

uint8_t acorn_machine_peek_memory(const acorn_machine_t *m, uint16_t addr)
{
    return EITHER(m, bbc_machine_peek_memory(m->bbc, addr),
                  elk_machine_peek_memory(m->elk, addr));
}

int acorn_machine_peek(const acorn_machine_t *m, acorn_space_t space,
                       int bank, uint32_t addr, uint8_t *out, size_t len)
{
    return m != NULL ? EITHER(m, bbc_machine_peek(m->bbc, space, bank, addr, out, len),
                              elk_machine_peek(m->elk, space, bank, addr, out, len))
                     : -1;
}

int acorn_machine_poke(acorn_machine_t *m, acorn_space_t space, int bank,
                       uint32_t addr, const uint8_t *in, size_t len)
{
    return m != NULL ? EITHER(m, bbc_machine_poke(m->bbc, space, bank, addr, in, len),
                              elk_machine_poke(m->elk, space, bank, addr, in, len))
                     : -1;
}

uint16_t acorn_machine_pc(const acorn_machine_t *m)
{
    return EITHER(m, bbc_machine_pc(m->bbc), elk_machine_pc(m->elk));
}

uint8_t acorn_machine_s(const acorn_machine_t *m)
{
    return EITHER(m, bbc_machine_s(m->bbc), elk_machine_s(m->elk));
}

void acorn_machine_set_expansions(acorn_machine_t *m, unsigned flags)
{
    if (m->kind == ACORN_ELECTRON)
    {
        elk_machine_set_expansions(m->elk, flags);
    }
}

const uint8_t *acorn_machine_printer_bytes(acorn_machine_t *m, size_t *size)
{
    return m->kind == ACORN_BBC ? bbc_machine_printer_bytes(m->bbc, size)
                                : elk_machine_printer_bytes(m->elk, size);
}

size_t acorn_machine_printer_strobes(acorn_machine_t *m)
{
    return m->kind == ACORN_BBC ? bbc_machine_printer_strobes(m->bbc)
                                : elk_machine_printer_strobes(m->elk);
}

void acorn_machine_set_overclock(acorn_machine_t *m, unsigned ratio)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_overclock(m->bbc, ratio);
    }
    else
    {
        elk_machine_set_overclock(m->elk, ratio);
    }
}

unsigned acorn_machine_overclock(const acorn_machine_t *m)
{
    return m->kind == ACORN_BBC ? bbc_machine_overclock(m->bbc)
                                : elk_machine_overclock(m->elk);
}

void acorn_machine_set_board(acorn_machine_t *m, elk_board_t board, int option)
{
    if (m->kind == ACORN_ELECTRON)
    {
        elk_machine_set_board(m->elk, board, option);
    }
}

void acorn_machine_set_top_ram(acorn_machine_t *m, int slot, unsigned from)
{
    if (m->kind == ACORN_ELECTRON)
    {
        elk_machine_set_top_ram(m->elk, slot, from);
    }
}

void acorn_machine_set_sd(acorn_machine_t *m, int kind)
{
    if (m->kind == ACORN_ELECTRON)
    {
        elk_machine_set_sd(m->elk, kind);
    }
}

void acorn_machine_set_unrestricted(acorn_machine_t *m, int on)
{
    if (m->kind == ACORN_ELECTRON)
    {
        elk_machine_set_unrestricted(m->elk, on);
    }
}

void acorn_machine_regs(const acorn_machine_t *m, acorn_debug_ctx_t *regs)
{
    EITHER(m, bbc_machine_debug_context(m->bbc, regs),
           elk_machine_debug_context(m->elk, regs));
    regs->pc = acorn_machine_pc(m);
}

int acorn_machine_set_reg(acorn_machine_t *m, int reg, uint16_t value)
{
    return EITHER(m, bbc_machine_set_reg(m->bbc, reg, value),
                  elk_machine_set_reg(m->elk, reg, value));
}
