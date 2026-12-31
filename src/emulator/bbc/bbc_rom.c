#include "bbc_machine_internal.h"

#include <stdlib.h>
#include <string.h>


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

void bbc_stub_output_char(bbc_machine_t *m, uint8_t c)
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

void bbc_setup_system_stubs(bbc_machine_t *m)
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

void bbc_stub_osbyte(bbc_machine_t *m)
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

void bbc_machine_set_language_slot(bbc_machine_t *machine, int slot)
{
    if (machine != NULL && valid_slot(slot))
    {
        machine->language_slot = slot;
    }
}

__attribute__((noinline))
uint8_t bbc_slot_read_cold(const bbc_machine_t *m, int slot, uint16_t off,
                           uint8_t floating)
{
    bbc_carrier_t *c = m->carrier[slot];

    if (m->slot_kind[slot] != SLOT_CARRIER || c == NULL)
    {
        return floating;
    }
    return bbc_carrier_read(c, off);
}

__attribute__((noinline))
uint8_t bbc_slot_peek_cold(const bbc_machine_t *m, int slot, uint16_t off)
{
    bbc_carrier_t *c = m->carrier[slot];

    if (m->slot_kind[slot] != SLOT_CARRIER || c == NULL)
    {
        return 0;
    }
    return bbc_carrier_peek(c, off);
}

/* Free the carrier a slot held, when it held one. */
static void drop_carrier(bbc_machine_t *machine, int slot)
{
    bbc_carrier_destroy(machine->carrier[slot]);
    machine->carrier[slot] = NULL;
}

int bbc_machine_set_slot_carrier(bbc_machine_t *machine, int slot,
                                 bbc_carrier_type_t type, const uint8_t *data,
                                 size_t size)
{
    bbc_carrier_t *c;

    if (machine == NULL || !valid_slot(slot))
    {
        return -1;
    }
    c = bbc_carrier_create(type, data, size);
    if (c == NULL)
    {
        return -1;
    }
    drop_carrier(machine, slot);
    machine->carrier[slot] = c;
    machine->slot_kind[slot] = SLOT_CARRIER;
    return 0;
}

int bbc_machine_set_slot_rom(bbc_machine_t *machine, int slot,
                             const uint8_t *data, size_t size)
{
    if (machine == NULL || !valid_slot(slot) || data == NULL ||
        (size != BBC_MACHINE_ROM_SIZE && size != BBC_MACHINE_ROM_SIZE / 2u))
    {
        return -1;
    }
    drop_carrier(machine, slot);
    memcpy(machine->slots[slot], data, size);
    if (size != BBC_MACHINE_ROM_SIZE)
    {
        memcpy(machine->slots[slot] + size, data, size);
    }
    machine->slot_kind[slot] = SLOT_ROM;
    return 0;
}

int bbc_machine_carrier_bank(const bbc_machine_t *machine, int slot)
{
    if (machine == NULL || !valid_slot(slot) ||
        machine->slot_kind[slot] != SLOT_CARRIER)
    {
        return -1;
    }
    return (int)bbc_carrier_bank(machine->carrier[slot]);
}

void bbc_machine_set_slot_ram(bbc_machine_t *machine, int slot)
{
    if (machine == NULL || !valid_slot(slot))
    {
        return;
    }
    drop_carrier(machine, slot);
    memset(machine->slots[slot], 0, BBC_MACHINE_ROM_SIZE);
    machine->slot_kind[slot] = SLOT_RAM;
}

/* Lock or release a RAM bank, as a lock register does. */
void bbc_slot_lock(bbc_machine_t *machine, int slot, int locked)
{
    if ((machine->slot_kind[slot] == SLOT_RAM ||
         machine->slot_kind[slot] == SLOT_RAM_AQR) &&
        locked != 0)
    {
        machine->slot_kind[slot] = SLOT_RAM_LOCKED;
    }
    else if (machine->slot_kind[slot] == SLOT_RAM_LOCKED && locked == 0)
    {
        machine->slot_kind[slot] =
            aqr_has(&machine->aqr[0], slot) != 0 ||
                    aqr_has(&machine->aqr[1], slot) != 0
                ? SLOT_RAM_AQR
                : SLOT_RAM;
    }
}

/* A write-protect switch: the bank starts locked and a cold reset puts it
 * back. */
void bbc_machine_set_slot_lock(bbc_machine_t *machine, int slot, int locked)
{
    if (machine == NULL || !valid_slot(slot))
    {
        return;
    }
    bbc_slot_lock(machine, slot, locked);
    if (locked != 0)
    {
        machine->lock_on |= (uint16_t)(1u << slot);
    }
    else
    {
        machine->lock_on &= (uint16_t)~(1u << slot);
    }
}

void bbc_machine_set_abr(bbc_machine_t *machine, int cart, int first_slot)
{
    if (machine != NULL && (cart == 0 || cart == 1) && valid_slot(first_slot))
    {
        machine->abr[cart] = (uint8_t)(first_slot + 1);
    }
}

void bbc_machine_set_mastersd(bbc_machine_t *machine, int on)
{
    if (machine != NULL && machine->model == BBC_MODEL_MASTER128)
    {
        machine->msd_fitted = on != 0;
        if (on == 0)
        {
            machine->msd_bank = 0;
            sd_spi_detach_card(&machine->msd);
        }
        sd_spi_reset(&machine->msd);
    }
}

int bbc_machine_set_mastersd_image(bbc_machine_t *machine, int slot,
                                   const uint8_t *data, size_t size)
{
    if (machine == NULL || machine->msd_fitted == 0 || !valid_slot(slot) ||
        data == NULL || size != BBC_MACHINE_ROM_SIZE ||
        !bbc_slot_is_ram(machine->slot_kind[slot]))
    {
        return -1;
    }
    memcpy(machine->msd_image, data, size);
    memcpy(machine->slots[slot], data, size);
    machine->msd_bank = slot + 1;
    return 0;
}

int bbc_machine_set_aqr(bbc_machine_t *machine, int cart, int first_slot)
{
    if (machine == NULL || (cart != 0 && cart != 1) ||
        !valid_slot(first_slot) || !valid_slot(first_slot + 1) ||
        aqr_fit(&machine->aqr[cart], first_slot) != 0)
    {
        return -1;
    }
    for (int i = 0; i < 2; i++)
    {
        if (machine->slot_kind[first_slot + i] == SLOT_RAM)
        {
            machine->slot_kind[first_slot + i] = SLOT_RAM_AQR;
        }
    }
    aqr_load(&machine->aqr[cart], machine->slots[first_slot]);
    return 0;
}

void bbc_machine_set_slot_nv(bbc_machine_t *machine, int slot, int nv)
{
    if (machine == NULL || !valid_slot(slot))
    {
        return;
    }
    if (nv != 0)
    {
        machine->slot_nv |= (uint16_t)(1u << slot);
    }
    else
    {
        machine->slot_nv &= (uint16_t)~(1u << slot);
    }
}

uint16_t bbc_machine_nv_banks(const bbc_machine_t *machine)
{
    uint16_t banks = 0;

    for (int slot = 0; machine != NULL && slot < BBC_MACHINE_SLOT_COUNT; slot++)
    {
        if ((machine->slot_nv & (1u << slot)) != 0u &&
            bbc_slot_is_ram(machine->slot_kind[slot]))
        {
            banks |= (uint16_t)(1u << slot);
        }
    }
    return banks;
}

size_t bbc_machine_nv_read(const bbc_machine_t *machine, uint8_t *out,
                           size_t cap)
{
    size_t n = 0;

    if (machine == NULL)
    {
        return 0;
    }
    for (int slot = 0; slot < BBC_MACHINE_SLOT_COUNT; slot++)
    {
        if ((machine->slot_nv & (1u << slot)) != 0u &&
            bbc_slot_is_ram(machine->slot_kind[slot]))
        {
            if (out != NULL && n + BBC_MACHINE_ROM_SIZE <= cap)
            {
                memcpy(out + n, machine->slots[slot], BBC_MACHINE_ROM_SIZE);
            }
            n += BBC_MACHINE_ROM_SIZE;
        }
    }
    for (int i = 0; i < 2; i++)
    {
        if (machine->aqr[i].first != 0u &&
            (machine->slot_nv & (1u << (machine->aqr[i].first - 1))) != 0u)
        {
            if (out != NULL && n + AQR_SIZE <= cap)
            {
                memcpy(out + n, machine->aqr[i].store, AQR_SIZE);
            }
            n += AQR_SIZE;
        }
    }
    return n;
}

int bbc_machine_nv_write(bbc_machine_t *machine, const uint8_t *data,
                         size_t size)
{
    size_t n = 0;

    if (machine == NULL || size != bbc_machine_nv_read(machine, NULL, 0))
    {
        return -1;
    }
    for (int slot = 0; slot < BBC_MACHINE_SLOT_COUNT; slot++)
    {
        if ((machine->slot_nv & (1u << slot)) != 0u &&
            bbc_slot_is_ram(machine->slot_kind[slot]))
        {
            memcpy(machine->slots[slot], data + n, BBC_MACHINE_ROM_SIZE);
            n += BBC_MACHINE_ROM_SIZE;
        }
    }
    for (int i = 0; i < 2; i++)
    {
        if (machine->aqr[i].first != 0u &&
            (machine->slot_nv & (1u << (machine->aqr[i].first - 1))) != 0u)
        {
            memcpy(machine->aqr[i].store, data + n, AQR_SIZE);
            aqr_load(&machine->aqr[i], machine->slots[machine->aqr[i].first - 1]);
            n += AQR_SIZE;
        }
    }
    return 0;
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
    if ((machine->video_ula_control & 2u) == 0u)
    {
        /* Text the MOS printed. A program that never calls it has put its
         * text in screen memory, which is read below. */
        acorn_text_snapshot(&machine->text, out, cap);
        for (size_t i = 0; out[i] != '\0'; i++)
        {
            if (out[i] != ' ' && out[i] != '\n')
            {
                return;
            }
        }
        out[0] = '\0';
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
    char snapshot[ACORN_TEXT_MAX_ROWS * (ACORN_TEXT_MAX_COLS + 1) + 1];

    if (text == NULL)
    {
        return 0;
    }
    bbc_machine_text_snapshot(machine, snapshot, sizeof(snapshot));
    return strstr(snapshot, text) != NULL ? 1 : 0;
}
