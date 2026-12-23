#include "acorn_machine.h"

#include <stdlib.h>

#define BBC_ONLY(m, call, fail) \
    ((m)->kind == ACORN_BBC ? (call) : (fail))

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
    (void)m;
    return BBC_MACHINE_FIELD_CYCLES;
}

void acorn_machine_reset(acorn_machine_t *m, bbc_machine_reset_t kind)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_reset(m->bbc, kind);
    }
}

void acorn_machine_run_cycles(acorn_machine_t *m, uint64_t cycles)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_run_cycles(m->bbc, cycles);
    }
}

void acorn_machine_run_field(acorn_machine_t *m)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_run_field(m->bbc);
    }
}

uint64_t acorn_machine_cycles(const acorn_machine_t *m)
{
    return BBC_ONLY(m, bbc_machine_cycles(m->bbc), 0);
}

uint32_t acorn_machine_field_count(const acorn_machine_t *m)
{
    return BBC_ONLY(m, bbc_machine_field_count(m->bbc), 0);
}

void acorn_machine_render(const acorn_machine_t *m, bbc_frame_t *frame)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_render(m->bbc, frame);
    }
}

size_t acorn_machine_take_audio(acorn_machine_t *m, int16_t *out, size_t cap)
{
    return BBC_ONLY(m, bbc_machine_take_audio(m->bbc, out, cap), 0);
}

int acorn_machine_key(acorn_machine_t *m, int key, int down)
{
    return BBC_ONLY(m, bbc_machine_key(m->bbc, key, down), -1);
}

int acorn_machine_key_named(acorn_machine_t *m, const char *name, int down)
{
    return BBC_ONLY(m, bbc_machine_key_named(m->bbc, name, down), -1);
}

int acorn_machine_type_text(acorn_machine_t *m, const char *text)
{
    return BBC_ONLY(m, bbc_machine_type_text(m->bbc, text), -1);
}

int acorn_machine_keys_pending(const acorn_machine_t *m)
{
    return BBC_ONLY(m, bbc_machine_keys_pending(m->bbc), 0);
}

int acorn_machine_load_system_rom(acorn_machine_t *m, const uint8_t *data,
                                  size_t size)
{
    return BBC_ONLY(m, bbc_machine_load_system_rom(m->bbc, data, size), -1);
}

int acorn_machine_has_system_rom(const acorn_machine_t *m)
{
    return BBC_ONLY(m, bbc_machine_has_system_rom(m->bbc), 0);
}

int acorn_machine_set_slot_rom(acorn_machine_t *m, int slot,
                               const uint8_t *data, size_t size)
{
    return BBC_ONLY(m, bbc_machine_set_slot_rom(m->bbc, slot, data, size), -1);
}

void acorn_machine_set_slot_ram(acorn_machine_t *m, int slot)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_set_slot_ram(m->bbc, slot);
    }
}

int acorn_machine_load_tape(acorn_machine_t *m, const uint8_t *data,
                            size_t size)
{
    return BBC_ONLY(m, bbc_machine_load_tape(m->bbc, data, size), -1);
}

int acorn_machine_cassette_motor(const acorn_machine_t *m)
{
    return BBC_ONLY(m, bbc_machine_cassette_motor(m->bbc), 0);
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
    *count = 0;
    *initial_level = 0;
    *duration_ticks = 0;
    return NULL;
}

int acorn_machine_insert_disc(acorn_machine_t *m, int drive, uint8_t *data,
                              size_t size, int sides, bbc_disc_layout_t layout,
                              int writable)
{
    return BBC_ONLY(m, bbc_machine_insert_disc(m->bbc, drive, data, size, sides,
                                               layout, writable), -1);
}

void acorn_machine_eject_disc(acorn_machine_t *m, int drive)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_eject_disc(m->bbc, drive);
    }
}

int acorn_machine_take_disc_dirty(acorn_machine_t *m, int drive)
{
    return BBC_ONLY(m, bbc_machine_take_disc_dirty(m->bbc, drive), 0);
}

int acorn_machine_attach_mmb(acorn_machine_t *m, const mmc_backing_t *backing,
                             int writable)
{
    return BBC_ONLY(m, bbc_machine_attach_mmb(m->bbc, backing, writable), -1);
}

void acorn_machine_detach_mmb(acorn_machine_t *m)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_detach_mmb(m->bbc);
    }
}

void acorn_machine_text_snapshot(const acorn_machine_t *m, char *out,
                                 size_t cap)
{
    if (m->kind == ACORN_BBC)
    {
        bbc_machine_text_snapshot(m->bbc, out, cap);
    }
    else if (cap > 0)
    {
        out[0] = '\0';
    }
}

int acorn_machine_text_contains(const acorn_machine_t *m, const char *text)
{
    return BBC_ONLY(m, bbc_machine_text_contains(m->bbc, text), 0);
}

uint8_t acorn_machine_peek_memory(const acorn_machine_t *m, uint16_t addr)
{
    return BBC_ONLY(m, bbc_machine_peek_memory(m->bbc, addr), 0xFF);
}

uint16_t acorn_machine_pc(const acorn_machine_t *m)
{
    return BBC_ONLY(m, bbc_machine_pc(m->bbc), 0);
}

uint8_t acorn_machine_s(const acorn_machine_t *m)
{
    return BBC_ONLY(m, bbc_machine_s(m->bbc), 0);
}
