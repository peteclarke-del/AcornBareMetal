#include "bbc_machine_internal.h"

/* Master 128 SHEILA (&FE00-&FEFF): reached only for I/O addresses, so the
 * calls stay out of the per-cycle path. */
uint8_t bbc_master_sheila_read(bbc_machine_t *m, uint16_t addr)
{
    if (addr == 0xFE00u)
    {
        return m->crtc_address;
    }
    if (addr == 0xFE01u)
    {
        return bbc_crtc_read(&m->video, m->crtc_address & 0x1Fu);
    }
    if (addr >= 0xFE08u && addr <= 0xFE0Fu)
    {
        return bbc_acia_read(m, addr);
    }
    if (addr == 0xFE10u)
    {
        return m->ula;
    }
    if (addr >= 0xFE18u && addr <= 0xFE1Bu)
    {
        return bbc_adc_read(&m->adc, addr & 3u);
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
        return bbc_via_read(m, &m->sysvia, (uint8_t)(addr - 0xFE40u), 0);
    }
    if (addr >= 0xFE60u && addr <= 0xFE6Fu)
    {
        return bbc_via_read(m, &m->uservia, (uint8_t)(addr - 0xFE60u), 1);
    }
    if (addr >= 0xFEE0u && addr <= 0xFEE7u && bbc_tube_visible(m))
    {
        return tube_host_read(m->tube, addr & 7u, m->cycles, 1);
    }
    return 0xFFu;
}

/* The CRTC register the address register selects as the debugger sees it:
 * the value last written, though the part reads R0 to R11 back as 0. */
static uint8_t crtc_peek(const bbc_machine_t *m)
{
    unsigned reg = m->crtc_address & 0x1Fu;

    return reg < 16u ? m->video.r[reg] : bbc_crtc_read(&m->video, reg);
}

/* The Master map of bbc_master_sheila_read, without effects. */
static uint8_t master_sheila_peek(const bbc_machine_t *m, uint16_t addr)
{
    if (addr == 0xFE00u)
    {
        return m->crtc_address;
    }
    if (addr == 0xFE01u)
    {
        return crtc_peek(m);
    }
    if (addr >= 0xFE08u && addr <= 0xFE0Fu)
    {
        return bbc_acia_peek(m, addr);
    }
    if (addr == 0xFE10u)
    {
        return m->ula;
    }
    if (addr >= 0xFE18u && addr <= 0xFE1Bu)
    {
        return bbc_adc_read(&m->adc, addr & 3u);
    }
    if (addr >= 0xFE28u && addr <= 0xFE2Fu)
    {
        return wd1770_peek(&m->wdc, addr & 3u);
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
        return bbc_via_peek(m, &m->sysvia, (uint8_t)(addr - 0xFE40u), 0);
    }
    if (addr >= 0xFE60u && addr <= 0xFE6Fu)
    {
        return bbc_via_peek(m, &m->uservia, (uint8_t)(addr - 0xFE60u), 1);
    }
    if (addr >= 0xFEE0u && addr <= 0xFEE7u && bbc_tube_visible(m))
    {
        return tube_ula_host_read(&m->tube->ula, addr & 7u, 0);
    }
    return 0xFFu;
}

/* The Model B and B+ map of mem_read_b, without effects. */
uint8_t bbc_peek_io(const bbc_machine_t *m, uint16_t addr)
{
    if (m->model == BBC_MODEL_MASTER128)
    {
        return master_sheila_peek(m, addr);
    }
    switch (addr & 0xFFE0u)
    {
    case 0xFE00u:
        if (addr < 0xFE08u)
        {
            return (addr & 1u) == 0u ? m->crtc_address
                                     : crtc_peek(m);
        }
        return addr < 0xFE10u ? bbc_acia_peek(m, addr) : 0xFEu;
    case 0xFE80u:
        if (m->model == BBC_MODEL_BPLUS)
        {
            return (addr & 4u) != 0u ? wd1770_peek(&m->wdc, addr & 3u) : 0xFEu;
        }
        return i8271_peek(&m->fdc, addr & 7u);
    case 0xFEC0u:
        return bbc_adc_read(&m->adc, addr & 3u);
    case 0xFE40u:
        return bbc_via_peek(m, &m->sysvia, (uint8_t)(addr & 0x0Fu), 0);
    case 0xFE60u:
        return bbc_via_peek(m, &m->uservia, (uint8_t)(addr & 0x0Fu), 1);
    case 0xFEE0u:
        return addr < 0xFEE8u && m->tube != NULL
                   ? tube_ula_host_read(&m->tube->ula, addr & 7u, 0)
                   : 0xFEu;
    default:
        return 0xFEu;
    }
}

void bbc_master_sheila_write(bbc_machine_t *m, uint16_t addr, uint8_t value)
{
    if (addr == 0xFE00u)
    {
        m->crtc_address = value;
        return;
    }
    if (addr == 0xFE01u)
    {
        bbc_video_crtc_write(m, value);
        return;
    }
    if (addr >= 0xFE08u && addr <= 0xFE0Fu)
    {
        bbc_acia_write(m, addr, value);
        return;
    }
    if (addr == 0xFE10u)
    {
        bbc_ula_write(m, value);
        return;
    }
    if (addr >= 0xFE28u && addr <= 0xFE2Fu)
    {
        wd1770_write(&m->wdc, addr & 3u, value, m->cycles);
        return;
    }
    if (addr >= 0xFE24u && addr <= 0xFE27u)
    {
        bbc_drive_control_write(m, value);
        return;
    }
    if ((addr & 0xFFF0u) == 0xFE20u)
    {
        if ((addr & 1u) == 0u)
        {
            bbc_video_ula_write(m, value);
        }
        else
        {
            bbc_video_palette_write(m, value);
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
        bbc_video_acccon_write(m, value);
        return;
    }
    if (addr >= 0xFE40u && addr <= 0xFE4Fu)
    {
        bbc_via_write(m, &m->sysvia, (uint8_t)(addr - 0xFE40u), value, 0);
        return;
    }
    if (addr >= 0xFE60u && addr <= 0xFE6Fu)
    {
        bbc_via_write(m, &m->uservia, (uint8_t)(addr - 0xFE60u), value, 1);
        return;
    }
    if (addr >= 0xFE18u && addr <= 0xFE1Bu)
    {
        bbc_adc_write_sync(m, addr & 3u, value);
        return;
    }
    if (addr >= 0xFEE0u && addr <= 0xFEE7u && bbc_tube_visible(m))
    {
        tube_host_write(m->tube, addr & 7u, value, m->cycles);
    }
}
