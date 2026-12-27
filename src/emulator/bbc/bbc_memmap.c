#include "bbc_machine_internal.h"

/* Master 128 SHEILA (&FE00-&FEFF) decode, one entry per 8 bytes. Each
 * device mirrors through its whole window: the CRTC, ACIA, serial ULA and ADC
 * on their low address bits, the VIAs every 16 bytes, ROMSEL (&FE30-&FE33)
 * and ACCCON (&FE34-&FE37) every 4. The floppy controller sits at &FE28 and
 * its drive control at &FE24. */
typedef enum
{
    FE_NONE,
    FE_CRTC,
    FE_ACIA,
    FE_SERIAL_ULA,
    FE_ADC,
    FE_VIDEO_ULA,
    FE_DRIVE_CONTROL,
    FE_FDC,
    FE_ROMSEL,
    FE_ACCCON,
    FE_SYSVIA,
    FE_USERVIA,
    FE_TUBE
} fe_region_t;

static fe_region_t master_fe_decode(uint16_t addr)
{
    switch ((addr >> 3) & 0x1Fu)
    {
    case 0:
        return FE_CRTC;
    case 1:
        return FE_ACIA;
    case 2:
        return FE_SERIAL_ULA;
    case 3:
        return FE_ADC;
    case 4:
        return (addr & 4u) != 0u ? FE_DRIVE_CONTROL : FE_VIDEO_ULA;
    case 5:
        return FE_FDC;
    case 6:
        return (addr & 4u) != 0u ? FE_ACCCON : FE_ROMSEL;
    case 8:
    case 9:
    case 10:
    case 11:
        return FE_SYSVIA;
    case 12:
    case 13:
    case 14:
    case 15:
        return FE_USERVIA;
    case 28:
        return FE_TUBE;
    default:
        return FE_NONE;
    }
}

uint8_t bbc_master_sheila_read(bbc_machine_t *m, uint16_t addr)
{
    switch (master_fe_decode(addr))
    {
    case FE_CRTC:
        return (addr & 1u) == 0u ? m->crtc_address
                                 : bbc_crtc_read_clear(&m->video,
                                                       m->crtc_address & 0x1Fu);
    case FE_ACIA:
        return bbc_acia_read(m, addr);
    case FE_SERIAL_ULA:
        return m->ula;
    case FE_ADC:
        return bbc_adc_read(&m->adc, addr & 3u);
    case FE_FDC:
        return wd1770_read(&m->wdc, addr & 3u, m->cycles);
    case FE_VIDEO_ULA:
        return (addr & 1u) == 0u
                   ? m->video_ula_control
                   : m->video_ula_palette[m->crtc_address & 0x0Fu];
    case FE_ROMSEL:
        return m->romsel;
    case FE_ACCCON:
        return m->acccon;
    case FE_SYSVIA:
        return bbc_via_read(m, &m->sysvia, (uint8_t)(addr & 0x0Fu), 0);
    case FE_USERVIA:
        return bbc_via_read(m, &m->uservia, (uint8_t)(addr & 0x0Fu), 1);
    case FE_TUBE:
        if (addr <= 0xFEE7u && bbc_tube_visible(m))
        {
            return tube_host_read(m->tube, addr & 7u, m->cycles, 1);
        }
        return 0xFFu;
    default:
        return 0xFFu;
    }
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
    if ((m->acccon & 0x40u) != 0u)
    {
        return m->system_rom_active != 0 ? m->system_rom[addr - 0xC000u] : 0;
    }
    switch (master_fe_decode(addr))
    {
    case FE_CRTC:
        return (addr & 1u) == 0u ? m->crtc_address : crtc_peek(m);
    case FE_ACIA:
        return bbc_acia_peek(m, addr);
    case FE_SERIAL_ULA:
        return m->ula;
    case FE_ADC:
        return bbc_adc_read(&m->adc, addr & 3u);
    case FE_FDC:
        return wd1770_peek(&m->wdc, addr & 3u);
    case FE_VIDEO_ULA:
        return (addr & 1u) == 0u
                   ? m->video_ula_control
                   : m->video_ula_palette[m->crtc_address & 0x0Fu];
    case FE_ROMSEL:
        return m->romsel;
    case FE_ACCCON:
        return m->acccon;
    case FE_SYSVIA:
        return bbc_via_peek(m, &m->sysvia, (uint8_t)(addr & 0x0Fu), 0);
    case FE_USERVIA:
        return bbc_via_peek(m, &m->uservia, (uint8_t)(addr & 0x0Fu), 1);
    case FE_TUBE:
        if (addr <= 0xFEE7u && bbc_tube_visible(m))
        {
            return tube_ula_host_read(&m->tube->ula, addr & 7u, 0);
        }
        return 0xFFu;
    default:
        return 0xFFu;
    }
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
    switch (master_fe_decode(addr))
    {
    case FE_CRTC:
        if ((addr & 1u) == 0u)
        {
            m->crtc_address = value;
        }
        else
        {
            bbc_video_crtc_write(m, value);
        }
        break;
    case FE_ACIA:
        bbc_acia_write(m, addr, value);
        break;
    case FE_SERIAL_ULA:
        bbc_ula_write(m, value);
        break;
    case FE_ADC:
        bbc_adc_write_sync(m, addr & 3u, value);
        break;
    case FE_FDC:
        wd1770_write(&m->wdc, addr & 3u, value, m->cycles);
        break;
    case FE_DRIVE_CONTROL:
        bbc_drive_control_write(m, value);
        break;
    case FE_VIDEO_ULA:
        if ((addr & 1u) == 0u)
        {
            bbc_video_ula_write(m, value);
        }
        else
        {
            bbc_video_palette_write(m, value);
        }
        break;
    case FE_ROMSEL:
        m->romsel = value;
        break;
    case FE_ACCCON:
        bbc_video_acccon_write(m, value);
        break;
    case FE_SYSVIA:
        bbc_via_write(m, &m->sysvia, (uint8_t)(addr & 0x0Fu), value, 0);
        break;
    case FE_USERVIA:
        bbc_via_write(m, &m->uservia, (uint8_t)(addr & 0x0Fu), value, 1);
        break;
    case FE_TUBE:
        if (addr <= 0xFEE7u && bbc_tube_visible(m))
        {
            tube_host_write(m->tube, addr & 7u, value, m->cycles);
        }
        break;
    default:
        break;
    }
}
