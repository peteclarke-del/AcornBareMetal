#include <qe6502/qe6502.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROM_SIZE 16384u
#define SCREEN_SIZE 1024u
#define SHADOW_SIZE 0x4C00u
#define HAZEL_SIZE 8192u
#define OUTPUT_SIZE 4096u
#define MAX_STEPS 12000000u

enum
{
    SLOT_ABSENT = 0,
    SLOT_ROM = 1,
    SLOT_RAM = 2
};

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
} via_t;

typedef struct
{
    uint8_t ram[65536];
    uint8_t slots[16][ROM_SIZE];
    uint8_t slot_kind[16];
    uint8_t andy[ROM_SIZE];
    uint8_t hazel[HAZEL_SIZE];
    uint8_t shadow[SHADOW_SIZE];
    uint8_t screen[SCREEN_SIZE];
    uint8_t lynne[SCREEN_SIZE];

    uint8_t romsel;
    uint8_t acccon;
    uint8_t ula;
    uint8_t acia_control;
    uint8_t acia_status;
    uint8_t acia_rx_data;
    uint8_t acia_pending_byte;
    int acia_pending;
    int cts;
    int last_irq;
    int printer_ack;
    int printer_pending;
    int printer_mode;
    int flow_mode;
    int overrun_mode;
    int tone_mode;
    int port_mode;
    int tone_running;
    int tone_rx_done;
    uint32_t tone_ticks;
    int flow_done;
    int overrun_stage;
    uint32_t overrun_cycle;
    int overrun_done;
    int acia_irq_line;
    uint32_t acia_irq_until;
    int printer_ack_pending;
    uint32_t printer_ack_due;
    int printer_wait_seen;
    uint32_t printer_wait_cycle;
    int port_ready_seen;
    uint32_t port_ready_cycle;
    int port_event[4];

    via_t sysvia;
    via_t uservia;

    uint64_t bus_cycles;
    char output[OUTPUT_SIZE];
    size_t output_len;
    uint8_t tx_capture[512];
    size_t tx_len;
    uint8_t printer_capture[64];
    size_t printer_len;
    size_t printer_strobes;
    int main_row;
    int main_col;
    int lynne_row;
    int lynne_col;
    qe6502_t cpu;
    int cpu_active;
} smoke_t;

static smoke_t s;
static int failures;
static uint64_t last_steps;
static uint16_t last_pc;

static int bytes_contain(const uint8_t *haystack, size_t haystack_len,
                         const char *needle, size_t needle_len)
{
    size_t i;

    for (i = 0; i + needle_len <= haystack_len; i++)
    {
        if (memcmp(haystack + i, needle, needle_len) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static void screen_clear(uint8_t *screen)
{
    memset(screen, 0x20, SCREEN_SIZE);
}

static void screen_scroll_if_needed(uint8_t *screen, int *row)
{
    if (*row < 25)
    {
        return;
    }
    memmove(screen, screen + 40, SCREEN_SIZE - 40);
    memset(screen + SCREEN_SIZE - 40, 0x20, 40);
    *row = 24;
}

static void output_char(uint8_t c)
{
    uint8_t ch = (uint8_t)(c & 0x7Fu);
    uint8_t *screen;
    int *row;
    int *col;

    if (s.output_len + 2u < sizeof(s.output))
    {
        s.output[s.output_len++] = (char)c;
        s.output[s.output_len] = '\0';
    }

    if ((s.acccon & 0x01u) != 0u)
    {
        screen = s.lynne;
        row = &s.lynne_row;
        col = &s.lynne_col;
    }
    else
    {
        screen = s.screen;
        row = &s.main_row;
        col = &s.main_col;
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
    screen[(*row) * 40 + *col] = ch;
    (*col)++;
    if (*col >= 40)
    {
        *col = 0;
        (*row)++;
        screen_scroll_if_needed(screen, row);
    }
}

static int screen_has_text(const uint8_t *screen, const char *text)
{
    size_t n = strlen(text);
    size_t i;

    for (i = 0; i + n <= SCREEN_SIZE; i++)
    {
        if (memcmp(screen + i, text, n) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static void setup_system_stubs(void)
{
    s.ram[0xFF00] = 0x6Cu;
    s.ram[0xFF01] = 0xFEu;
    s.ram[0xFF02] = 0x00u;
    s.ram[0xFFEE] = 0x60u;
    s.ram[0xFFF4] = 0x60u;
    s.ram[0xFFFE] = 0x00u;
    s.ram[0xFFFF] = 0xFFu;
}

static void smoke_reset_all(void)
{
    memset(&s, 0, sizeof(s));
    screen_clear(s.screen);
    screen_clear(s.lynne);
    s.cts = 1;
    s.last_irq = -1;
    setup_system_stubs();
}

static int load_rom_slot(int slot, const char *dir, const char *rel,
                         const char *mode, int kind)
{
    char path[1024];
    FILE *f;
    size_t got;

    snprintf(path, sizeof(path), "%s/%s", dir, rel);
    f = fopen(path, "rb");
    if (f == NULL)
    {
        fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    got = fread(s.slots[slot], 1, ROM_SIZE, f);
    fclose(f);
    if (got != ROM_SIZE)
    {
        fprintf(stderr, "%s is short (%zu bytes)\n", path, got);
        return 0;
    }
    s.slot_kind[slot] = (uint8_t)kind;

    memset(s.slots[slot] + 0x3F00, 0, 32);
    if (mode != NULL)
    {
        size_t n = strlen(mode);
        if (n > 31u)
        {
            n = 31u;
        }
        memcpy(s.slots[slot] + 0x3F00, mode, n);
    }
    return 1;
}

static int load_rom_half(int slot, const char *dir, const char *rel,
                         size_t offset)
{
    char path[1024];
    FILE *f;
    size_t got;

    snprintf(path, sizeof(path), "%s/%s", dir, rel);
    f = fopen(path, "rb");
    if (f == NULL)
    {
        fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    if (fseek(f, (long)offset, SEEK_SET) != 0)
    {
        fclose(f);
        fprintf(stderr, "cannot seek %s\n", path);
        return 0;
    }
    got = fread(s.slots[slot], 1, ROM_SIZE, f);
    fclose(f);
    if (got != ROM_SIZE)
    {
        fprintf(stderr, "%s half is short (%zu bytes)\n", path, got);
        return 0;
    }
    s.slot_kind[slot] = SLOT_ROM;
    return 1;
}

static uint8_t via_t1_low(const via_t *v)
{
    return (uint8_t)(v->t1_counter & 0xFFu);
}

static uint8_t via_t1_high(const via_t *v)
{
    return (uint8_t)(v->t1_counter >> 8);
}

static uint8_t via_read(via_t *v, uint8_t offset, int is_user)
{
    uint8_t value = 0xFFu;

    switch (offset)
    {
    case 0x0:
        value = v->orb;
        v->ifr &= (uint8_t)~0x18u;
        break;
    case 0x1:
    case 0xF:
        value = v->ora;
        v->ifr &= (uint8_t)~0x03u;
        break;
    case 0x2:
        value = v->ddrb;
        break;
    case 0x3:
        value = v->ddra;
        break;
    case 0x4:
        value = via_t1_low(v);
        v->ifr &= (uint8_t)~0x40u;
        break;
    case 0x5:
        value = via_t1_high(v);
        break;
    case 0x6:
        value = (uint8_t)(v->t1_latch & 0xFFu);
        break;
    case 0x7:
        value = (uint8_t)(v->t1_latch >> 8);
        break;
    case 0x8:
        value = (uint8_t)(v->t2_counter & 0xFFu);
        v->ifr &= (uint8_t)~0x20u;
        break;
    case 0x9:
        value = (uint8_t)(v->t2_counter >> 8);
        break;
    case 0xB:
        value = v->acr;
        break;
    case 0xC:
        value = v->pcr;
        break;
    case 0xD:
        value = (uint8_t)(v->ifr & 0x7Fu);
        if ((v->ifr & v->ier & 0x7Fu) != 0u)
        {
            value |= 0x80u;
        }
        break;
    case 0xE:
        value = (uint8_t)(v->ier | 0x80u);
        break;
    default:
        break;
    }
    (void)is_user;
    return value;
}

static void via_write(via_t *v, uint8_t offset, uint8_t value, int is_user)
{
    uint8_t old_pcr;

    switch (offset)
    {
    case 0x0:
        v->orb = value;
        v->ifr &= (uint8_t)~0x18u;
        break;
    case 0x1:
        v->ora = value;
        v->ifr &= (uint8_t)~0x03u;
        break;
    case 0x2:
        v->ddrb = value;
        break;
    case 0x3:
        v->ddra = value;
        break;
    case 0x4:
        v->t1_latch = (uint16_t)((v->t1_latch & 0xFF00u) | value);
        v->ifr &= (uint8_t)~0x40u;
        break;
    case 0x5:
        v->t1_latch = (uint16_t)((v->t1_latch & 0x00FFu) | ((uint16_t)value << 8));
        v->t1_counter = v->t1_latch;
        v->t1_running = 1;
        v->ifr &= (uint8_t)~0x40u;
        if (is_user == 0 && s.tone_mode != 0)
        {
            s.tone_running = 1;
            s.tone_ticks = 0;
            s.tone_rx_done = 0;
        }
        break;
    case 0x6:
        v->t1_latch = (uint16_t)((v->t1_latch & 0xFF00u) | value);
        break;
    case 0x7:
        v->t1_latch = (uint16_t)((v->t1_latch & 0x00FFu) | ((uint16_t)value << 8));
        break;
    case 0x8:
        v->t2_latch = (uint16_t)((v->t2_latch & 0xFF00u) | value);
        v->ifr &= (uint8_t)~0x20u;
        break;
    case 0x9:
        v->t2_latch = (uint16_t)((v->t2_latch & 0x00FFu) | ((uint16_t)value << 8));
        v->t2_counter = v->t2_latch;
        v->t2_running = 1;
        v->ifr &= (uint8_t)~0x20u;
        break;
    case 0xA:
        break;
    case 0xB:
        if ((v->acr & 0x40u) != 0u && (value & 0x40u) == 0u)
        {
            v->t1_running = 0;
        }
        v->acr = value;
        break;
    case 0xC:
        old_pcr = v->pcr;
        v->pcr = value;
        if (is_user != 0 && s.printer_mode != 0)
        {
            if ((old_pcr & 0x0Eu) == 0x0Cu && (value & 0x0Eu) == 0x0Eu)
            {
                if (s.printer_len < sizeof(s.printer_capture))
                {
                    s.printer_capture[s.printer_len++] = v->ora;
                }
                s.printer_strobes++;
                if (s.printer_ack != 0)
                {
                    s.printer_ack_pending = 1;
                    s.printer_ack_due = (uint32_t)(s.bus_cycles + 100u);
                }
                else
                {
                    s.printer_pending = 1;
                }
            }
        }
        break;
    case 0xD:
        v->ifr &= (uint8_t)~value;
        break;
    case 0xE:
        if ((value & 0x80u) != 0u)
        {
            v->ier |= (uint8_t)(value & 0x7Fu);
        }
        else
        {
            v->ier &= (uint8_t)~(value & 0x7Fu);
        }
        break;
    default:
        break;
    }
}

static void via_tick(via_t *v)
{
    if (v->t1_running != 0)
    {
        if (v->t1_counter == 0u)
        {
            v->ifr |= 0x40u;
            if ((v->acr & 0x40u) != 0u)
            {
                v->t1_counter = v->t1_latch;
            }
            else
            {
                v->t1_running = 0;
            }
        }
        else
        {
            v->t1_counter--;
            if (v->t1_counter == 0u)
            {
                v->ifr |= 0x40u;
                if ((v->acr & 0x40u) != 0u)
                {
                    v->t1_counter = v->t1_latch;
                }
                else
                {
                    v->t1_running = 0;
                }
            }
        }
    }
    if (v->t2_running != 0)
    {
        if (v->t2_counter == 0u)
        {
            v->ifr |= 0x20u;
            if ((v->acr & 0x20u) != 0u)
            {
                v->t2_counter = v->t2_latch;
            }
            else
            {
                v->t2_running = 0;
            }
        }
        else
        {
            v->t2_counter--;
            if (v->t2_counter == 0u)
            {
                v->ifr |= 0x20u;
                if ((v->acr & 0x20u) != 0u)
                {
                    v->t2_counter = v->t2_latch;
                }
                else
                {
                    v->t2_running = 0;
                }
            }
        }
    }
}

static uint8_t acia_status_value(void)
{
    return (uint8_t)((s.acia_status & (uint8_t)~0x08u) | (s.cts != 0 ? 0x08u : 0u));
}

static uint8_t acia_read(uint16_t addr)
{
    if ((addr & 1u) == 0u)
    {
        return acia_status_value();
    }
    s.acia_status &= (uint8_t)~(0x01u | 0x20u);
    return s.acia_rx_data;
}

static void acia_write(uint16_t addr, uint8_t value)
{
    if ((addr & 1u) == 0u)
    {
        s.acia_control = value;
        s.acia_status &= (uint8_t)~(0x70u | 0x01u);
        if ((value & 0x03u) == 0x03u)
        {
            s.acia_status &= (uint8_t)~(0x01u | 0x20u | 0x40u | 0x10u);
            s.acia_rx_data = 0;
            s.acia_pending = 0;
            s.acia_status |= 0x02u;
        }
        else
        {
            if (s.acia_pending == 0)
            {
                s.acia_status |= 0x02u;
            }
            else
            {
                s.acia_status &= (uint8_t)~0x02u;
            }
        }
        return;
    }

    if (s.cts != 0)
    {
        if (s.tx_len < sizeof(s.tx_capture))
        {
            s.tx_capture[s.tx_len++] = value;
        }
        s.acia_status |= 0x02u;
    }
    else
    {
        s.acia_pending = 1;
        s.acia_pending_byte = value;
        s.acia_status &= (uint8_t)~0x02u;
    }
}

static void ula_write(uint8_t value)
{
    s.ula = value;
}

static uint8_t mem_read(uint16_t addr)
{
    if (addr >= 0xFE00u)
    {
        if (addr >= 0xFE08u && addr <= 0xFE0Fu)
        {
            return acia_read(addr);
        }
        if (addr == 0xFE10u)
        {
            return s.ula;
        }
        if (addr == 0xFE30u)
        {
            return s.romsel;
        }
        if (addr == 0xFE34u)
        {
            return s.acccon;
        }
        if (addr >= 0xFE40u && addr <= 0xFE4Fu)
        {
            return via_read(&s.sysvia, (uint8_t)(addr - 0xFE40u), 0);
        }
        if (addr >= 0xFE60u && addr <= 0xFE6Fu)
        {
            return via_read(&s.uservia, (uint8_t)(addr - 0xFE60u), 1);
        }
        return s.ram[addr];
    }
    if (addr >= 0xFC00u && addr <= 0xFDFFu)
    {
        if ((s.acccon & 0x20u) != 0u)
        {
            int slot = s.romsel & 0x0Fu;
            if (s.slot_kind[slot] != SLOT_ABSENT)
            {
                size_t offset = (addr >= 0xFD00u ? 0x3D00u : 0x3C00u) + (addr & 0xFFu);
                return s.slots[slot][offset];
            }
            return 0;
        }
        return 0xFFu;
    }
    if (addr >= 0xC000u && addr <= 0xDFFFu)
    {
        if ((s.acccon & 0x08u) != 0u)
        {
            return s.hazel[addr - 0xC000u];
        }
        return 0;
    }
    if (addr >= 0x8000u && addr <= 0xBFFFu)
    {
        size_t offset = (size_t)(addr - 0x8000u);
        if ((s.romsel & 0x80u) != 0u)
        {
            return s.andy[offset];
        }
        {
            int slot = s.romsel & 0x0Fu;
            if (s.slot_kind[slot] != SLOT_ABSENT)
            {
                return s.slots[slot][offset];
            }
        }
        return 0;
    }
    if (addr >= 0x7C00u && addr <= 0x7FFFu)
    {
        if ((s.acccon & 0x04u) != 0u)
        {
            return s.lynne[addr - 0x7C00u];
        }
        return s.screen[addr - 0x7C00u];
    }
    if (addr >= 0x3000u && addr <= 0x7BFFu)
    {
        if ((s.acccon & 0x04u) != 0u)
        {
            return s.shadow[addr - 0x3000u];
        }
        return s.ram[addr];
    }
    return s.ram[addr];
}

static void mem_write(uint16_t addr, uint8_t value)
{
    if (addr >= 0xFE00u)
    {
        if (addr >= 0xFE08u && addr <= 0xFE0Fu)
        {
            acia_write(addr, value);
            return;
        }
        if (addr == 0xFE10u)
        {
            ula_write(value);
            return;
        }
        if (addr == 0xFE30u)
        {
            s.romsel = value;
            return;
        }
        if (addr == 0xFE34u)
        {
            s.acccon = value;
            return;
        }
        if (addr >= 0xFE40u && addr <= 0xFE4Fu)
        {
            via_write(&s.sysvia, (uint8_t)(addr - 0xFE40u), value, 0);
            return;
        }
        if (addr >= 0xFE60u && addr <= 0xFE6Fu)
        {
            via_write(&s.uservia, (uint8_t)(addr - 0xFE60u), value, 1);
            return;
        }
        s.ram[addr] = value;
        return;
    }
    if (addr >= 0xFC00u && addr <= 0xFDFFu)
    {
        return;
    }
    if (addr >= 0xC000u && addr <= 0xDFFFu)
    {
        if ((s.acccon & 0x08u) != 0u)
        {
            s.hazel[addr - 0xC000u] = value;
        }
        return;
    }
    if (addr >= 0x8000u && addr <= 0xBFFFu)
    {
        size_t offset = (size_t)(addr - 0x8000u);
        if ((s.romsel & 0x80u) != 0u)
        {
            s.andy[offset] = value;
            return;
        }
        {
            int slot = s.romsel & 0x0Fu;
            if (s.slot_kind[slot] == SLOT_RAM)
            {
                s.slots[slot][offset] = value;
            }
        }
        return;
    }
    if (addr >= 0x7C00u && addr <= 0x7FFFu)
    {
        if ((s.acccon & 0x04u) != 0u)
        {
            s.lynne[addr - 0x7C00u] = value;
        }
        else
        {
            s.screen[addr - 0x7C00u] = value;
        }
        return;
    }
    if (addr >= 0x3000u && addr <= 0x7BFFu)
    {
        if ((s.acccon & 0x06u) != 0u)
        {
            s.shadow[addr - 0x3000u] = value;
        }
        else
        {
            s.ram[addr] = value;
        }
        return;
    }
    s.ram[addr] = value;
}

static void osbyte_call(void)
{
    uint8_t a = qe6502_get_a(&s.cpu);
    uint8_t x = qe6502_get_x(&s.cpu);

    if (a == 107u)
    {
        if (x == 0u)
        {
            s.acccon &= (uint8_t)~0x20u;
        }
        else if (x == 1u)
        {
            s.acccon |= 0x20u;
        }
    }
}

static void update_irq(void)
{
    int level = 0;

    if ((s.uservia.ifr & s.uservia.ier & 0x7Fu) != 0u ||
        (s.sysvia.ifr & s.sysvia.ier & 0x7Fu) != 0u)
    {
        level = 1;
    }
    if (s.acia_irq_line != 0)
    {
        level = 1;
    }
    if (level != s.last_irq && s.cpu_active != 0)
    {
        qe6502_irq_assert(&s.cpu, (uint8_t)level);
        s.last_irq = level;
    }
}

static void update_scenarios(void)
{
    if (s.flow_mode != 0 && s.flow_done == 0 &&
        strstr(s.output, "RS423 TX BLOCKED") != NULL)
    {
        s.flow_done = 1;
        s.cts = 1;
        if (s.acia_pending != 0)
        {
            if (s.tx_len < sizeof(s.tx_capture))
            {
                s.tx_capture[s.tx_len++] = s.acia_pending_byte;
            }
            s.acia_pending = 0;
            s.acia_status |= 0x02u;
        }
    }

    if (s.overrun_mode != 0)
    {
        if (s.overrun_stage == 0 && strstr(s.output, "RS423 READY") != NULL)
        {
            s.overrun_stage = 1;
            s.overrun_cycle = (uint32_t)s.bus_cycles;
        }
        if (s.overrun_stage == 1 && s.overrun_done == 0 &&
            s.bus_cycles > (uint64_t)s.overrun_cycle + 500u)
        {
            s.acia_status |= (0x01u | 0x20u);
            s.acia_rx_data = 0x41u;
            s.acia_irq_line = 1;
            s.acia_irq_until = (uint32_t)(s.bus_cycles + 200u);
            s.overrun_done = 1;
        }
    }

    if (s.printer_mode != 0)
    {
        if (s.printer_wait_seen == 0 &&
            strstr(s.output, "PRINTER WAIT") != NULL)
        {
            s.printer_wait_seen = 1;
            s.printer_wait_cycle = (uint32_t)s.bus_cycles;
        }
        if (s.printer_wait_seen != 0 && s.printer_ack == 0 &&
            s.bus_cycles > (uint64_t)s.printer_wait_cycle + 500u)
        {
            s.printer_ack = 1;
            if (s.printer_pending != 0)
            {
                s.uservia.ifr |= 0x01u;
                s.printer_pending = 0;
            }
        }
        if (s.printer_ack_pending != 0 &&
            s.bus_cycles >= (uint64_t)s.printer_ack_due)
        {
            s.uservia.ifr |= 0x01u;
            s.printer_ack_pending = 0;
        }
    }

    if (s.port_mode != 0)
    {
        if (s.port_ready_seen == 0 &&
            strstr(s.output, "USER VIA READY") != NULL)
        {
            s.port_ready_seen = 1;
            s.port_ready_cycle = (uint32_t)s.bus_cycles;
        }
        if (s.port_ready_seen != 0)
        {
            if (s.port_event[0] == 0 &&
                s.bus_cycles >= (uint64_t)s.port_ready_cycle + 500u)
            {
                s.uservia.ifr |= 0x10u;
                s.port_event[0] = 1;
            }
            if (s.port_event[1] == 0 &&
                s.bus_cycles >= (uint64_t)s.port_ready_cycle + 1000u)
            {
                s.port_event[1] = 1;
            }
            if (s.port_event[2] == 0 &&
                s.bus_cycles >= (uint64_t)s.port_ready_cycle + 1500u)
            {
                s.port_event[2] = 1;
            }
            if (s.port_event[3] == 0 &&
                s.bus_cycles >= (uint64_t)s.port_ready_cycle + 2000u)
            {
                s.uservia.ifr |= 0x08u;
                s.port_event[3] = 1;
            }
        }
    }
}

static void tick_machine(void)
{
    s.bus_cycles++;
    if ((s.bus_cycles & 1u) == 0u)
    {
        via_tick(&s.sysvia);
        via_tick(&s.uservia);
        if (s.tone_mode != 0 && s.tone_running != 0)
        {
            if (s.tone_ticks < 1000000u)
            {
                s.tone_ticks++;
            }
            if (s.tone_rx_done == 0 && s.tone_ticks >= 28333u)
            {
                s.acia_status |= 0x01u;
                s.acia_rx_data = 0x55u;
                s.tone_rx_done = 1;
            }
        }
    }
    if (s.acia_irq_line != 0 &&
        s.bus_cycles >= (uint64_t)s.acia_irq_until)
    {
        s.acia_irq_line = 0;
    }
    update_irq();
    update_scenarios();
}

static void begin_cpu(uint16_t pc, uint8_t a, uint8_t x, uint8_t y,
                      uint8_t sp, qe6502_tick_t *tick_out)
{
    s.cpu = qe6502_setup(qe6502_model_65c12);
    (void)qe6502_restart(&s.cpu);
    qe6502_set_s(&s.cpu, sp);
    qe6502_set_p(&s.cpu, (uint8_t)(qe6502_flag_UN | qe6502_flag_I));
    qe6502_set_a(&s.cpu, a);
    qe6502_set_x(&s.cpu, x);
    qe6502_set_y(&s.cpu, y);
    s.cpu_active = 1;
    s.last_irq = -1;
    *tick_out = qe6502_goto(&s.cpu, pc);
}

static int run_language(uint16_t pc, const char *pass_text)
{
    qe6502_tick_t tick;
    uint64_t steps = 0;
    int fail_seen = 0;

    s.output[0] = '\0';
    s.output_len = 0;
    last_steps = 0;
    last_pc = pc;
    begin_cpu(pc, 0, 0, 0, 0xFFu, &tick);

    while (steps < MAX_STEPS)
    {
        uint8_t data;

        update_irq();
        last_steps = steps;
        last_pc = qe6502_get_pc(&s.cpu);
        if (strstr(s.output, pass_text) != NULL)
        {
            s.cpu_active = 0;
            return 1;
        }
        if (strstr(s.output, "FAIL") != NULL)
        {
            fail_seen++;
            if (fail_seen > 200)
            {
                s.cpu_active = 0;
                return 0;
            }
        }
        if (qe6502_is_jammed(tick) != 0u)
        {
            break;
        }

        if (qe6502_is_fetch(tick) != 0u && tick.address == 0xFFEEu)
        {
            output_char(qe6502_get_a(&s.cpu));
            data = 0x60u;
        }
        else if (qe6502_is_fetch(tick) != 0u && tick.address == 0xFFF4u)
        {
            osbyte_call();
            data = 0x60u;
        }
        else if (qe6502_is_write(tick) != 0u)
        {
            data = tick.bus;
            mem_write(tick.address, data);
        }
        else
        {
            data = mem_read(tick.address);
        }

        tick = qe6502_tick(&s.cpu, data);
        steps++;
        tick_machine();
    }
    s.cpu_active = 0;
    return strstr(s.output, pass_text) != NULL;
}

static int run_service(uint16_t entry, uint8_t a, uint8_t x, uint8_t y,
                       uint8_t *end_a, uint8_t *end_y)
{
    qe6502_tick_t tick;
    uint64_t steps = 0;

    s.ram[0x01FE] = 0x00u;
    s.ram[0x01FF] = 0x00u;
    begin_cpu(entry, a, x, y, 0xFDu, &tick);

    while (steps < MAX_STEPS)
    {
        uint8_t data;

        update_irq();
        if (qe6502_is_fetch(tick) != 0u && tick.address == 0x0000u)
        {
            if (end_a != NULL)
            {
                *end_a = qe6502_get_a(&s.cpu);
            }
            if (end_y != NULL)
            {
                *end_y = qe6502_get_y(&s.cpu);
            }
            s.cpu_active = 0;
            return 1;
        }
        if (qe6502_is_jammed(tick) != 0u)
        {
            break;
        }

        if (qe6502_is_fetch(tick) != 0u && tick.address == 0xFFEEu)
        {
            output_char(qe6502_get_a(&s.cpu));
            data = 0x60u;
        }
        else if (qe6502_is_fetch(tick) != 0u && tick.address == 0xFFF4u)
        {
            osbyte_call();
            data = 0x60u;
        }
        else if (qe6502_is_write(tick) != 0u)
        {
            data = tick.bus;
            mem_write(tick.address, data);
        }
        else
        {
            data = mem_read(tick.address);
        }

        tick = qe6502_tick(&s.cpu, data);
        steps++;
        tick_machine();
    }
    s.cpu_active = 0;
    return 0;
}

static void check(int condition, const char *name)
{
    if (condition)
    {
        printf("ok - %s\n", name);
    }
    else
    {
        printf("not ok - %s (output: %s; pc=0x%04X steps=%llu; "
               "ifr=%02X r10=%02X r12=%02X r13=%02X r14=%02X)\n",
               name, s.output, last_pc,
               (unsigned long long)last_steps, s.uservia.ifr,
               s.ram[0x10], s.ram[0x12], s.ram[0x13], s.ram[0x14]);
        failures++;
    }
}

static void test_memory_paging(const char *dir)
{
    smoke_reset_all();
    if (!load_rom_slot(8, dir, "roms/synthetic_memory_paging_rom.rom",
                       "memory_paging", SLOT_ROM))
    {
        failures++;
        return;
    }
    s.romsel = 8;
    s.slot_kind[0] = SLOT_RAM;
    s.slot_kind[1] = SLOT_RAM;
    s.slot_kind[2] = SLOT_RAM;
    s.slot_kind[3] = SLOT_RAM;
    s.slot_kind[4] = SLOT_RAM;
    s.slot_kind[5] = SLOT_RAM;
    s.slot_kind[6] = SLOT_RAM;
    s.slot_kind[7] = SLOT_RAM;
    check(run_language(0x8100u, "MEMORY PAGING PASS") &&
              strstr(s.output, "PAGING READY") != NULL &&
              screen_has_text(s.lynne, "MEMORY PAGING PASS"),
          "memory_paging");
}

static void test_rs423(const char *dir)
{
    static const struct
    {
        const char *mode;
        const char *pass;
        int flow;
        int overrun;
    } cases[] = {
        {"acia_registers", "RS423 ACIA PASS", 0, 0},
        {"baud_format", "RS423 BAUD PASS", 0, 0},
        {"flow_control", "RS423 FLOW PASS", 1, 0},
        {"overrun_irq", "RS423 OVERRUN PASS", 0, 1},
    };
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        char name[64];
        int ok;

        smoke_reset_all();
        snprintf(name, sizeof(name), "rs423/%s", cases[i].mode);
        if (!load_rom_slot(8, dir, "roms/synthetic_rs423_rom.rom",
                           cases[i].mode, SLOT_ROM))
        {
            failures++;
            continue;
        }
        s.romsel = 8;
        if (cases[i].flow != 0)
        {
            s.cts = 0;
            s.flow_mode = 1;
        }
        if (cases[i].overrun != 0)
        {
            s.overrun_mode = 1;
        }
        ok = run_language(0x8100u, cases[i].pass);
        if (ok && cases[i].flow != 0)
        {
            ok = s.tx_len == 1u && s.tx_capture[0] == 0x55u &&
                 strstr(s.output, "RS423 TX BLOCKED") != NULL;
        }
        if (ok && cases[i].overrun != 0)
        {
            ok = s.ram[0x0010] != 0u;
        }
        check(ok, name);
    }
}

static void test_tape(const char *dir)
{
    smoke_reset_all();
    if (!load_rom_slot(8, dir, "roms/synthetic_tape_rom.rom",
                       "tone_timing", SLOT_ROM))
    {
        failures++;
        return;
    }
    s.romsel = 8;
    s.tone_mode = 1;
    check(run_language(0x8100u, "CASSETTE TONE PASS"), "tape/tone_timing");

    smoke_reset_all();
    if (!load_rom_slot(8, dir, "roms/synthetic_tape_rom.rom",
                       "baud_rates", SLOT_ROM))
    {
        failures++;
        return;
    }
    s.romsel = 8;
    check(run_language(0x8100u, "CASSETTE BAUD PASS"), "tape/baud_rates");
}

static void test_printer(const char *dir)
{
    int ok;

    smoke_reset_all();
    if (!load_rom_slot(8, dir, "roms/synthetic_printer_rom.rom",
                       "ack_busy", SLOT_ROM))
    {
        failures++;
        return;
    }
    s.romsel = 8;
    s.printer_mode = 1;
    ok = run_language(0x8100u, "PRINTER ACK PASS") &&
         strstr(s.output, "PRINTER WAIT") != NULL &&
         s.printer_len == 8u && s.printer_strobes == 8u &&
         memcmp(s.printer_capture, "ACK-TEST", 8) == 0;
    check(ok, "printer/ack_busy");
}

static void test_user_via(const char *dir)
{
    smoke_reset_all();
    if (!load_rom_slot(8, dir, "roms/synthetic_user_via_rom.rom",
                       "registers_timers", SLOT_ROM))
    {
        failures++;
        return;
    }
    s.romsel = 8;
    check(run_language(0x8100u, "USER VIA REGS PASS"),
          "user_via/registers_timers");

    smoke_reset_all();
    if (!load_rom_slot(8, dir, "roms/synthetic_user_via_rom.rom",
                       "user_port_irq", SLOT_ROM))
    {
        failures++;
        return;
    }
    s.romsel = 8;
    s.port_mode = 1;
    check(run_language(0x8100u, "USER VIA PORT PASS") &&
              s.ram[0x0010] == 2u,
          "user_via/user_port_irq");
}

static void test_cart_ram(const char *dir)
{
    int ok;

    smoke_reset_all();
    s.slot_kind[0] = SLOT_RAM;
    s.slot_kind[1] = SLOT_RAM;
    if (!load_rom_slot(8, dir, "roms/synthetic_cart_ram_rom.rom",
                       "break_persist", SLOT_ROM))
    {
        failures++;
        return;
    }
    s.romsel = 8;
    ok = run_language(0x8100u, "CART RAM BREAK");
    check(ok, "cart_ram/break_persist/cold");

    if (!ok)
    {
        return;
    }
    s.romsel = 8;
    check(run_language(0x8100u, "CART RAM PASS"),
          "cart_ram/break_persist/soft_break");
}

static void test_cart_ifj(const char *dir)
{
    smoke_reset_all();
    if (!load_rom_slot(0, dir, "roms/synthetic_cart_ifj_rom.rom",
                       "ifj_route", SLOT_ROM))
    {
        failures++;
        return;
    }
    s.romsel = 0;
    check(run_language(0x8100u, "CART IFJ PASS"), "cart_ifj/ifj_route");
}

static void test_help_roms(const char *dir)
{
    static const char *names[] = {
        "a", "b", "c", "d"
    };
    size_t i;

    for (i = 0; i < 4u; i++)
    {
        char rel[128];
        char label[64];
        uint8_t end_a = 0;
        uint8_t end_y = 0;
        int ok;

        smoke_reset_all();
        snprintf(rel, sizeof(rel), "roms/cartridge_help_rom_%s.rom", names[i]);
        snprintf(label, sizeof(label), "help_rom/%s", names[i]);
        if (!load_rom_slot(0, dir, rel, NULL, SLOT_ROM))
        {
            failures++;
            continue;
        }
        s.romsel = 0;
        /* Plain *HELP is passed on (A stays 9) so every ROM answers. */
        ok = run_service(0x8100u, 0x09u, 0x12u, 0x00u, &end_a, &end_y) &&
             end_a == 9u && end_y == 0u &&
             strstr(s.output, "CART HELP OK") != NULL;
        check(ok, label);
    }
}

static void test_pair_rom(const char *dir)
{
    uint8_t end_a = 0;
    uint8_t end_y = 0;
    int ok;

    smoke_reset_all();
    if (!load_rom_half(0, dir, "roms/cartridge_pair_32k_rom.rom", 0) ||
        !load_rom_half(1, dir, "roms/cartridge_pair_32k_rom.rom", ROM_SIZE))
    {
        failures++;
        return;
    }
    s.romsel = 0;
    ok = run_service(0x8100u, 0x09u, 0x12u, 0x00u, &end_a, &end_y) &&
         end_a == 9u && end_y == 0u &&
         strstr(s.output, "PAIR BANK SWITCH OK") != NULL;
    check(ok, "pair_32k");
}

static void test_romfs(const char *dir)
{
    static const char expected[] = "ROMFS-README-OK";
    char got[64];
    uint8_t end_a = 0;
    uint8_t end_y = 0;
    size_t i;
    int ok = 1;

    smoke_reset_all();
    if (!load_rom_slot(8, dir, "roms/cartridge_romfs_rom.rom", NULL, SLOT_ROM))
    {
        failures++;
        return;
    }
    s.romsel = 8;
    s.ram[0x00F4] = 8;
    if (!run_service(0x8100u, 0x0Du, 8u, 15u, &end_a, &end_y) || end_a != 0u)
    {
        check(0, "cartridge_romfs/rfs_readme");
        return;
    }
    memset(got, 0, sizeof(got));
    for (i = 0; i < sizeof(got) - 1u; i++)
    {
        end_a = 0;
        end_y = 0;
        if (!run_service(0x8100u, 0x0Eu, 8u, 0u, &end_a, &end_y) || end_a != 0u)
        {
            ok = 0;
            break;
        }
        got[i] = (char)end_y;
    }
    check(ok && bytes_contain((const uint8_t *)got, sizeof(got), expected,
                              sizeof(expected) - 1u),
          "cartridge_romfs/rfs_readme");
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : "build/fixtures";

    test_memory_paging(dir);
    test_rs423(dir);
    test_tape(dir);
    test_printer(dir);
    test_user_via(dir);
    test_cart_ram(dir);
    test_cart_ifj(dir);
    test_help_roms(dir);
    test_pair_rom(dir);
    test_romfs(dir);

    if (failures != 0)
    {
        printf("%d smoke test(s) failed\n", failures);
        return 1;
    }
    printf("all synthetic smoke checks passed\n");
    return 0;
}
