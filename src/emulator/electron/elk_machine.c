#include "elk_machine.h"
#include "../shared/aqr.h"

#include "acorn_cpu.h"
#include "acorn_oc_reference.h"
#include "audio_ring.h"
#include "bytes_equal.h"
#include "elk_exp.h"
#include "elk_tape.h"
#include "acorn_text.h"
#include "elk_timing.h"
#include "elk_ula.h"
#include "keyq.h"

#include <qe6502/qe6502.h>

#include <stdlib.h>
#include <string.h>

#include "disc_hfe.h"
#include "disc_open.h"

/* Tick within the last line with pixels at which the display end interrupt
 * is raised: the end of the fetch plus the ULA's horizontal sync delay. The
 * Electron User vertical split code puts it 24 to 40 ticks after the end of
 * the pixels. */
#define DISPLAY_END_TICK (ELK_FETCH_TICKS + 32u)
/* The real time clock interrupt comes at the end of scan line 99. */
#define RTC_LINE 100u

#define SOUND_AMPLITUDE 6000
#define CLOCK_HZ 2000000u

#define KEY_EVENTS 1024
#define KEY_HOLD 120000u
#define TUBE_STEP 16u
#define KEY_GAP 60000u
#define KEY_SHIFT_LEAD 60000u

struct elk_machine
{
    qe6502_t cpu;
    qe6502_tick_t tick;
    int cpu_active;
    int last_irq;
    int last_nmi;

    elk_ula_t ula;
    elk_exp_t exp;
    elk_tape_t tape;
    uint8_t ram[0x8000];
    uint8_t sram[0x8000];       /* turbo board RAM, as the CPU sees it */
    elk_board_t board;
    int mrb_mode;               /* 0 normal, 1 turbo, 2 64K */
    int mrb_mapped;
    int ostc_on;
    int unrestricted;
    int fetch_in_mos;           /* last opcode fetch was in &C000 to &DFFF */
    int text_pending;           /* a fetch at WRCHV awaits its second cycle */
    uint8_t text_char;
    uint16_t text_pc;
    uint8_t os[ELK_ROM_SIZE];
    uint8_t basic[ELK_ROM_SIZE];
    int have_os;
    uint8_t slot[ELK_SLOT_COUNT][ELK_ROM_SIZE];
    uint16_t open_from[ELK_SLOT_COUNT]; /* writes from this offset pass */
    uint8_t slot_kind[ELK_SLOT_COUNT]; /* 0 empty, 1 ROM, 2 RAM, 3 locked */
    uint16_t slot_nv;                  /* banks kept over a cold reset */
    uint16_t lock_on;                  /* banks locked at power on */
    uint8_t abr[2];                    /* first bank of each ABR cartridge, plus 1 */
    aqr_t aqr[2];                      /* AQR cartridges, by socket */

    tube_t *tube;               /* on the AP5, owned */
    uint32_t tube_due;
    uint64_t cycles;
    uint64_t cpu_ticks;         /* CPU ticks made while overclocked */
    uint32_t cpu_ratio;         /* CPU ticks per hardware cycle; 0 or 1 = off */
    uint32_t field_count;
    uint32_t field_goal;        /* field a stopped debug run is finishing, or 0 */
    acorn_debug_t *dbg;
    unsigned line;
    unsigned lt;
    uint16_t drawn_x;       /* pixels of the current line already drawn */
    uint8_t plane[ELK_ACTIVE_LINES][ELK_LINE_PIXELS];

    uint8_t keys[14];
    uint8_t ghost[14];  /* keys read as down by the matrix alone */
    uint8_t key_ghosting;
    keyq_t keyq;
    keyq_event_t keyq_ev[KEY_EVENTS];
    uint64_t ev_last_due;
    uint64_t pressed_at[ELK_KEY_COUNT];

    int snd_on;
    int snd_level;
    uint32_t snd_period;
    uint32_t snd_count;
    uint32_t snd_sum;
    uint32_t snd_n;
    uint32_t snd_phase;
    audio_ring_t audio;

    acorn_text_t text;
};

/* Sound and display -------------------------------------------------------*/

static void sound_restart(elk_machine_t *m)
{
    m->snd_level = 1;
    m->snd_period = 32u * ((uint32_t)m->ula.divider + 1u);
    m->snd_count = m->snd_period;
}

static void sound_update(elk_machine_t *m, unsigned reg)
{
    int on = m->ula.comms == ELK_COMMS_SOUND;

    if (on != m->snd_on)
    {
        m->snd_on = on;
        sound_restart(m);
    }
    else if (reg == 6 && on != 0)
    {
        sound_restart(m);
    }
}

static void sound_tick(elk_machine_t *m)
{
    if (m->snd_on != 0)
    {
        if (--m->snd_count == 0u)
        {
            m->snd_count = m->snd_period;
            m->snd_level ^= 1;
        }
        m->snd_sum += (uint32_t)m->snd_level;
    }
    m->snd_n++;
    m->snd_phase += AUDIO_RATE;
    if (m->snd_phase >= CLOCK_HZ)
    {
        int32_t v = 0;

        m->snd_phase -= CLOCK_HZ;
        if (m->snd_on != 0)
        {
            v = (int32_t)(2 * (int64_t)m->snd_sum - (int64_t)m->snd_n) *
                SOUND_AMPLITUDE / (int32_t)m->snd_n;
        }
        audio_ring_push(&m->audio, (int16_t)v);
        m->snd_sum = 0;
        m->snd_n = 0;
    }
}

/* The matrix has no diodes: a column reads a row as down when the two are
 * joined through any chain of held keys. Three keys at the corners of a
 * rectangle are the shortest chain. */
static void key_ghost_update(elk_machine_t *m)
{
    uint8_t reach[14];
    int changed;

    memset(m->ghost, 0, sizeof(m->ghost));
    if (m->key_ghosting == 0)
    {
        return;
    }
    memcpy(reach, m->keys, sizeof(reach));
    do
    {
        changed = 0;
        for (unsigned c = 0; c < 14u; c++)
        {
            for (unsigned c2 = c + 1u; c2 < 14u; c2++)
            {
                /* Columns sharing a held row are one conductor. */
                if ((reach[c] & reach[c2]) != 0u &&
                    reach[c] != reach[c2])
                {
                    reach[c] = reach[c2] = (uint8_t)(reach[c] | reach[c2]);
                    changed = 1;
                }
            }
        }
    } while (changed != 0);
    for (unsigned c = 0; c < 14u; c++)
    {
        m->ghost[c] = (uint8_t)(reach[c] & ~m->keys[c] & 0x0Fu);
    }
}

static void key_set(elk_machine_t *m, int key, int down)
{
    unsigned col = (unsigned)key >> 2;
    uint8_t bit = (uint8_t)(1u << (key & 3));

    if (down != 0)
    {
        m->keys[col] |= bit;
    }
    else
    {
        m->keys[col] &= (uint8_t)~bit;
    }
    if (m->key_ghosting != 0)
    {
        key_ghost_update(m);
    }
}

static void process_keys(elk_machine_t *m)
{
    keyq_event_t e;

    while (keyq_pop_due(&m->keyq, m->cycles, &e))
    {
        key_set(m, e.key, e.down);
    }
}

/* Draw the part of the current line the beam has passed, with the mode and
 * palette as they are before a register changes. The beam covers one byte
 * of eight pixels a tick, so a change lands on a byte boundary. */
static void draw_to(elk_machine_t *m, unsigned line, unsigned x)
{
    unsigned px = ELK_LINE_PIXELS / elk_mode_bytes(m->ula.mode);
    unsigned from = (m->drawn_x + px - 1u) / px * px;

    if (line >= ELK_ACTIVE_LINES)
    {
        return;
    }
    x = x / px * px;
    if (x > from)
    {
        elk_ula_draw_span(&m->ula, m->ram, line, from, x, m->plane[line]);
        m->drawn_x = (uint16_t)x;
    }
}

static void line_start(elk_machine_t *m)
{
    unsigned prev = m->line == 0u ? ELK_FIELD_LINES - 1u : m->line - 1u;

    if (prev < ELK_ACTIVE_LINES)
    {
        draw_to(m, prev, ELK_LINE_PIXELS);
        elk_ula_end_line(&m->ula);
    }
    m->drawn_x = 0;
    if (m->line == 0u)
    {
        elk_ula_field_start(&m->ula);
    }
    if (m->line == RTC_LINE)
    {
        elk_ula_raise(&m->ula, ELK_INT_RTC);
    }
    process_keys(m);
}

static void tape_tick(elk_machine_t *m)
{
    unsigned ev = 0;

    if (m->ula.comms == ELK_COMMS_CASSETTE_IN)
    {
        if (m->ula.motor != 0 && elk_tape_loaded(&m->tape) != 0)
        {
            ev = elk_tape_rx_tick(&m->tape);
        }
    }
    else if (m->ula.comms == ELK_COMMS_CASSETTE_OUT)
    {
        ev = elk_tape_tx_tick(&m->tape, m->ula.motor);
    }
    if ((ev & ELK_TAPE_EV_RX_BYTE) != 0u)
    {
        m->ula.tape_byte = m->tape.rx_byte;
        elk_ula_raise(&m->ula, ELK_INT_RECEIVE_FULL);
    }
    if ((ev & ELK_TAPE_EV_HIGH_TONE) != 0u)
    {
        elk_ula_raise(&m->ula, ELK_INT_HIGH_TONE);
    }
    if ((ev & ELK_TAPE_EV_TX_EMPTY) != 0u)
    {
        elk_ula_raise(&m->ula, ELK_INT_TRANSMIT_EMPTY);
    }
}

/* Kept out of line so a machine without a Tube pays one test per tick. */
static __attribute__((noinline)) void tube_step(elk_machine_t *m)
{
    if (--m->tube_due == 0u)
    {
        m->tube_due = TUBE_STEP;
        tube_run_to(m->tube, m->cycles);
    }
}

/* Run the machine for 'n' ticks with the CPU held. */
static inline __attribute__((always_inline)) void advance(elk_machine_t *m, unsigned n)
{
    while (n-- != 0u)
    {
        m->cycles++;
        if (m->tube != NULL)
        {
            tube_step(m);
        }
        sound_tick(m);
        tape_tick(m);
        if (++m->lt == ELK_LINE_TICKS)
        {
            m->lt = 0;
            if (++m->line == ELK_FIELD_LINES)
            {
                m->line = 0;
                m->field_count++;
            }
            line_start(m);
        }
        else if (m->lt == DISPLAY_END_TICK &&
                 m->line + 1u == elk_mode_lines(m->ula.mode))
        {
            elk_ula_raise(&m->ula, ELK_INT_DISPLAY_END);
        }
    }
}

/* Memory ------------------------------------------------------------------*/

/* Whether the CPU's RAM access goes to a turbo board's static RAM, which the
 * ULA cannot see and which runs at 2 MHz without being held off. The
 * Slogger board in turbo mode shadows &0000 to &2FFF, the RAM below the
 * mode 0 screen; in 64K mode all RAM is
 * shadowed except while the CPU runs the MOS in &C000 to &DFFF, whose screen
 * writes must reach the motherboard RAM. The OSTC covers &0000 to &2FFF
 * while its switch is on. */
static int sram_at(const elk_machine_t *m, uint16_t a)
{
    if (m->board == ELK_BOARD_MRB)
    {
        if (m->mrb_mapped == 0 || m->mrb_mode == 0)
        {
            return 0;
        }
        return a < 0x3000u || (m->mrb_mode == 2 && m->fetch_in_mos == 0);
    }
    return m->board == ELK_BOARD_OSTC && m->ostc_on != 0 && a < 0x3000u;
}

static elk_class_t classify(const elk_machine_t *m, uint16_t a)
{
    if (a < 0x8000u)
    {
        return sram_at(m, a) != 0 || m->unrestricted != 0 ? ELK_CLASS_FAST
                                                          : ELK_CLASS_RAM;
    }
    if (a < 0xC000u)
    {
        return (m->ula.rompage & 0x0Eu) == 8u ? ELK_CLASS_KEYBOARD
                                               : ELK_CLASS_ROM;
    }
    if (a >= 0xFC00u && a < 0xFE00u)
    {
        return ELK_CLASS_BUS;
    }
    if (a >= 0xFE00u && a < 0xFF00u)
    {
        return ELK_CLASS_ULA;
    }
    return ELK_CLASS_ROM;
}

/* The keyboard answers a read in ROM space: every column whose address line
 * is low puts its pressed keys on D0 to D3. */
static uint8_t keyboard_read(const elk_machine_t *m, uint16_t a)
{
    uint8_t v = 0;

    for (unsigned i = 0; i < 14u; i++)
    {
        if (((a >> i) & 1u) == 0u)
        {
            v |= m->keys[i] | m->ghost[i];
        }
    }
    return v & 0x0Fu;
}

static inline __attribute__((always_inline)) uint8_t
mem_read(elk_machine_t *m, uint16_t a, int effects)
{
    if (a < 0x8000u)
    {
        return sram_at(m, a) != 0 ? m->sram[a] : m->ram[a];
    }
    if (a < 0xC000u)
    {
        unsigned page = m->ula.rompage;

        if (page == 8u || page == 9u)
        {
            return keyboard_read(m, a);
        }
        if (page == 10u || page == 11u)
        {
            return m->basic[a & 0x3FFFu];
        }
        return m->slot_kind[page] != 0u ? m->slot[page][a & 0x3FFFu] : 0xFFu;
    }
    if (a >= 0xFC00u && a < 0xFE00u)
    {
        uint8_t v;

        return elk_exp_read(&m->exp, a, m->cycles, effects, &v) != 0 ? v
                                                                     : 0xFFu;
    }
    if (a >= 0xFE00u && a < 0xFF00u)
    {
        if (a >= 0xFE00u)
        {
            switch (a & 0x0Fu)
            {
            case 0:
                if (effects != 0)
                {
                    return elk_ula_read_status(&m->ula);
                }
                return (uint8_t)(0x80u | m->ula.status);
            case 4:
                if (effects != 0)
                {
                    m->ula.status &= (uint8_t)~ELK_INT_RECEIVE_FULL;
                }
                return m->ula.tape_byte;
            default:
                break;
            }
        }
        return 0xFFu;
    }
    return m->os[a & 0x3FFFu];
}

/* Write protect a sideways RAM bank, or release it. */
static int aqr_bank(const elk_machine_t *m, int slot)
{
    return aqr_has(&m->aqr[0], slot) || aqr_has(&m->aqr[1], slot);
}

static void lock_bank(elk_machine_t *m, int slot, int locked)
{
    if ((m->slot_kind[slot] == 2u || m->slot_kind[slot] == 4u) && locked != 0)
    {
        m->slot_kind[slot] = 3u;
    }
    else if (m->slot_kind[slot] == 3u && locked == 0)
    {
        m->slot_kind[slot] = aqr_bank(m, slot) != 0 ? 4u : 2u;
    }
}

/* An AQR's registers: &FCFC the page, &FCFD unlock, &FCFE lock. Every
 * cartridge sees the whole of FRED. */
static void aqr_write(elk_machine_t *m, uint16_t a, uint8_t v)
{
    for (int i = 0; i < 2; i++)
    {
        aqr_t *q = &m->aqr[i];
        int first = (int)q->first - 1;

        if (q->first == 0u)
        {
            continue;
        }
        if (a == 0xFCFCu)
        {
            q->reg = v;
            aqr_load(q, m->slot[first]);
        }
        else
        {
            lock_bank(m, first, a == 0xFCFEu);
            lock_bank(m, first + 1, a == 0xFCFEu);
        }
    }
}

/* A write to an unlocked AQR bank goes to its store and to both banks. */
static void aqr_bank_write(elk_machine_t *m, unsigned page, unsigned off,
                           uint8_t v)
{
    aqr_t *q = aqr_has(&m->aqr[0], (int)page) != 0 ? &m->aqr[0] : &m->aqr[1];

    aqr_poke(q, m->slot[q->first - 1], off, v);
}

/* ABR cartridges: a write to &FCDC to &FCDF unlocks or locks one of the 16K
 * banks of every ABR fitted. The state survives a reset. */
static void abr_lock(elk_machine_t *m, uint16_t a)
{
    for (int i = 0; i < 2; i++)
    {
        int slot = m->abr[i] - 1 + (int)((a >> 1) & 1u);

        if (m->abr[i] != 0u)
        {
            lock_bank(m, slot, (int)(a & 1u));
        }
    }
}

/* The ElkSD128's lock register: bank 6 is read-only when bit 6 is set and
 * bank 7 when bit 7 is clear. Above &3600 a locked bank still takes writes,
 * for the workspace the interface keeps at the top. */
static void sd128_lock(elk_machine_t *m)
{
    m->open_from[6] = 0x3601u;
    m->open_from[7] = 0x3601u;
    lock_bank(m, 6, (m->exp.sd.lock & 0x40u) != 0u);
    lock_bank(m, 7, (m->exp.sd.lock & 0x80u) == 0u);
}

static inline __attribute__((always_inline)) void
mem_write(elk_machine_t *m, uint16_t a, uint8_t v)
{
    if (a < 0x8000u)
    {
        if (sram_at(m, a) != 0)
        {
            m->sram[a] = v;
        }
        else
        {
            m->ram[a] = v;
        }
    }
    else if (a < 0xC000u)
    {
        unsigned page = m->ula.rompage;

        if (m->slot_kind[page] == 2u && page != 8u && page != 9u &&
            page != 10u && page != 11u)
        {
            m->slot[page][a & 0x3FFFu] = v;
        }
        else if (m->slot_kind[page] == 4u)
        {
            aqr_bank_write(m, page, a & 0x3FFFu, v);
        }
        else if (m->slot_kind[page] != 0u &&
                 (a & 0x3FFFu) >= m->open_from[page])
        {
            m->slot[page][a & 0x3FFFu] = v;
        }
    }
    else if (a >= 0xFC00u && a < 0xFE00u)
    {
        if (a == 0xFC7Fu && m->board == ELK_BOARD_MRB)
        {
            m->mrb_mapped = (v & 0x80u) == 0u;
        }
        if (a >= 0xFCDCu && a <= 0xFCDFu)
        {
            abr_lock(m, a);
        }
        if (a >= 0xFCFCu && a <= 0xFCFEu)
        {
            aqr_write(m, a, v);
        }
        elk_exp_write(&m->exp, a, v, m->cycles);
        if (a == 0xFC82u && m->exp.sd.kind == ELK_SD_128)
        {
            sd128_lock(m);
        }
    }
    else if (a >= 0xFE00u && a < 0xFF00u)
    {
        unsigned reg = a & 0x0Fu;
        unsigned comms = m->ula.comms;
        unsigned motor = m->ula.motor;

        if (reg == 4u && comms == ELK_COMMS_CASSETTE_OUT)
        {
            elk_tape_tx_write(&m->tape, v);
        }
        if (reg == 7u || reg >= 8u)
        {
            draw_to(m, m->line, m->lt * 8u);
        }
        if (elk_ula_write(&m->ula, reg, v) != 0)
        {
            sound_update(m, reg);
        }
        if (reg == 7u)
        {
            elk_tape_motor(&m->tape, m->ula.motor);
            if (m->ula.motor != motor)
            {
                DEVTRACE(DEVTRACE_TAPE, DEVTRACE_MOTOR, m->ula.motor, 0);
            }
            if (m->ula.comms != comms || m->ula.motor != motor)
            {
                elk_tape_idle(&m->tape);
            }
            if (m->ula.motor != 0 && motor == 0)
            {
                elk_tape_record_start(&m->tape);
            }
            if (m->ula.comms == ELK_COMMS_CASSETTE_OUT &&
                comms != ELK_COMMS_CASSETTE_OUT)
            {
                elk_ula_raise(&m->ula, ELK_INT_TRANSMIT_EMPTY);
            }
        }
    }
}

/* CPU ---------------------------------------------------------------------*/

static inline __attribute__((always_inline)) void update_irq(elk_machine_t *m)
{
    /* The expansions are run to this tick whatever the ULA's line says, so
     * their timers and the bus devices keep time while its interrupt waits. */
    int exp = elk_exp_irq(&m->exp, m->cycles);
    int level = elk_ula_irq(&m->ula) != 0 || exp != 0;

    acorn_cpu_irq_level(&m->cpu, &m->last_irq, level);
    acorn_cpu_nmi_level(&m->cpu, &m->last_nmi,
                        elk_exp_nmi(&m->exp, m->cycles));
}

/* The routine OSWRCH is vectored to. A program that writes through any of
 * OSWRCH, OSASCI and OSNEWL, or through the vector itself, runs this routine
 * with the character in A, so a fetch from it is the place to read it. */
static uint16_t wrchv(const elk_machine_t *m)
{
    const uint8_t *page = sram_at(m, 0x020Eu) != 0 ? m->sram : m->ram;

    return (uint16_t)(page[0x020E] | (page[0x020F] << 8));
}

/* One CPU tick. With hw set the ULA, sound and tape advance with it and a
 * contended access is held; clear, only the CPU runs, for the extra ticks
 * of an overclocked cycle. */
static inline __attribute__((always_inline)) void step_cpu(elk_machine_t *m,
                                                          int hw)
{
    qe6502_tick_t tick = m->tick;
    unsigned cost;
    uint8_t data;

    if (qe6502_is_jammed(tick) != 0u)
    {
        if (hw != 0)
        {
            advance(m, 1);
        }
        return;
    }
    if (m->text_pending != 0)
    {
        /* An interrupt turns the fetched opcode into a BRK-like sequence that
         * reads the same address again; only a real instruction moves on. */
        m->text_pending = 0;
        if (tick.address == (uint16_t)(m->text_pc + 1u))
        {
            acorn_text_put(&m->text, m->text_char);
        }
    }
    if (qe6502_is_fetch(tick) != 0u)
    {
        m->fetch_in_mos = (tick.address & 0xE000u) == 0xC000u;
    }
    if (hw != 0)
    {
        cost = elk_cycle_ticks(m->ula.mode, m->line, m->lt,
                               classify(m, tick.address));
        if (cost > 1u)
        {
            advance(m, cost - 1u);
        }
    }
    update_irq(m);
    if (qe6502_is_write(tick) != 0u)
    {
        data = tick.bus;
        mem_write(m, tick.address, data);
    }
    else
    {
        data = mem_read(m, tick.address, 1);
        if (qe6502_is_fetch(tick) != 0u && tick.address >= 0xC000u &&
            tick.address < 0xFC00u && tick.address == wrchv(m))
        {
            m->text_pending = 1;
            m->text_char = qe6502_get_a(&m->cpu);
            m->text_pc = tick.address;
        }
    }
    m->tick = qe6502_tick(&m->cpu, data);
    if (hw != 0)
    {
        advance(m, 1);
    }
}

/* The extra ticks of an overclocked cycle. A tick at &FC00 or above (ULA,
 * paging, expansions, vectors) ends the burst and is made on a hardware
 * cycle, so the extra ticks never reach a device: the interrupt levels are
 * synced once, for what the hardware tick's advance raised, and again on each
 * tick only while a Tube is fitted, whose line moves with the parasite. *
 * The CPU tick is called out of line: inlining qe6502_tick here as well
 * changed how the compiler laid out the ratio 1 run loops, costing them a
 * percent of an idle field. */
static inline __attribute__((always_inline)) void extra_ticks(elk_machine_t *m,
                                                              unsigned ratio)
{
    qe6502_tick_t tick = m->tick;
    const int tube = m->exp.tube != NULL;
    unsigned k;

    for (k = 1; k < ratio && tick.address < 0xFC00u; k++)
    {
        const int is_fetch = qe6502_is_fetch(tick) != 0u ? 1 : 0;
        uint8_t data;

        if (qe6502_is_jammed(tick) != 0u)
        {
            k = ratio;
            break;
        }
        if (m->text_pending != 0)
        {
            m->text_pending = 0;
            if (tick.address == (uint16_t)(m->text_pc + 1u))
            {
                acorn_text_put(&m->text, m->text_char);
            }
        }
        if (is_fetch != 0)
        {
            m->fetch_in_mos = (tick.address & 0xE000u) == 0xC000u;
        }
        if (tube != 0 || k == 1u)
        {
            update_irq(m);
        }
        if (qe6502_is_write(tick) != 0u)
        {
            data = tick.bus;
            mem_write(m, tick.address, data);
        }
        else
        {
            data = mem_read(m, tick.address, 1);
            if (is_fetch != 0 && tick.address >= 0xC000u &&
                tick.address < 0xFC00u && tick.address == wrchv(m))
            {
                m->text_pending = 1;
                m->text_char = qe6502_get_a(&m->cpu);
                m->text_pc = tick.address;
            }
        }
        tick = qe6502_tick_exported(&m->cpu, data);
    }
    m->tick = tick;
    m->cpu_ticks += k - 1u;
}

/* The CPU runs cpu_ratio ticks per hardware cycle until 'end' hardware
 * cycles, or, with by_field set, until the field counter moves. A tick at
 * &FC00 or above (ULA, paging, expansions, vectors) ends the burst and is
 * made on a hardware cycle. The extra ticks see memory as if on a board
 * with its own RAM: the ULA's contention is paid once per hardware cycle. */
#ifdef ACORN_OC_REFERENCE
static __attribute__((noinline)) void run_overclocked_reference(
    elk_machine_t *m, uint64_t end, int by_field)
{
    const unsigned ratio = m->cpu_ratio;
    const uint32_t field = m->field_count;
    unsigned k;

    while (by_field != 0 ? m->field_count == field : m->cycles < end)
    {
        step_cpu(m, 1);
        m->cpu_ticks++;
        for (k = 1; k < ratio && m->tick.address < 0xFC00u; k++)
        {
            step_cpu(m, 0);
            m->cpu_ticks++;
        }
    }
}
#endif

static __attribute__((noinline)) void run_overclocked(elk_machine_t *m,
                                                      uint64_t end,
                                                      int by_field)
{
    const unsigned ratio = m->cpu_ratio;
    const uint32_t field = m->field_count;

#ifdef ACORN_OC_REFERENCE
    if (acorn_oc_reference != 0)
    {
        run_overclocked_reference(m, end, by_field);
        return;
    }
#endif
    while (by_field != 0 ? m->field_count == field : m->cycles < end)
    {
        step_cpu(m, 1);
        m->cpu_ticks++;
        extra_ticks(m, ratio);
    }
}

void elk_machine_set_overclock(elk_machine_t *m, unsigned ratio)
{
    if (m != NULL)
    {
        m->cpu_ratio = ratio < 2u ? 1u : ratio;
    }
}

uint64_t elk_machine_cpu_ticks(const elk_machine_t *m)
{
    return m != NULL ? m->cpu_ticks : 0u;
}

unsigned elk_machine_overclock(const elk_machine_t *m)
{
    return m != NULL && m->cpu_ratio > 1u ? m->cpu_ratio : 1u;
}

/* Interface ---------------------------------------------------------------*/

elk_machine_t *elk_machine_create(void)
{
    elk_machine_t *m = (elk_machine_t *)calloc(1, sizeof(*m));

    if (m == NULL)
    {
        return NULL;
    }
    for (int i = 0; i < ELK_SLOT_COUNT; i++)
    {
        m->open_from[i] = 0xFFFFu;
    }
    memset(m->os, 0xFF, sizeof(m->os));
    memset(m->basic, 0xFF, sizeof(m->basic));
    elk_ula_reset(&m->ula, 1);
    elk_exp_init(&m->exp);
    elk_tape_init(&m->tape);
    acorn_text_reset(&m->text);
    keyq_init(&m->keyq, m->keyq_ev, KEY_EVENTS, KEY_EVENTS);
    m->last_irq = -1;
    m->last_nmi = -1;
    return m;
}

void elk_machine_destroy(elk_machine_t *machine)
{
    if (machine != NULL)
    {
        elk_tape_free(&machine->tape);
        tube_destroy(machine->tube);
        bus1m_destroy(machine->exp.bus);
        acorn_debug_free(machine->dbg);
        free(machine->aqr[0].store);
        free(machine->aqr[1].store);
    }
    free(machine);
}

bus1m_t *elk_machine_bus(const elk_machine_t *m)
{
    return m->exp.bus;
}

void elk_machine_set_bus(elk_machine_t *m, bus1m_t *bus)
{
    if (m->exp.bus != bus)
    {
        bus1m_destroy(m->exp.bus);
    }
    m->exp.bus = bus;
    elk_exp_refresh(&m->exp);
}

void elk_machine_set_tube(elk_machine_t *m, tube_t *tube)
{
    if (m->tube != tube)
    {
        tube_destroy(m->tube);
    }
    m->tube = tube;
    m->exp.tube = tube;
    m->exp.tube_irq_gen = tube != NULL ? tube_ula_line_gen(&tube->ula) - 1u : 0u;
    m->tube_due = TUBE_STEP;
    if (tube != NULL)
    {
        tube_rebase(tube, m->cycles);
    }
}

tube_t *elk_machine_tube(const elk_machine_t *m)
{
    return m->tube;
}

void elk_machine_reset(elk_machine_t *m, bbc_machine_reset_t kind)
{
    if (m == NULL)
    {
        return;
    }
    elk_tape_motor(&m->tape, 0);
    if (kind == BBC_MACHINE_RESET_COLD)
    {
        memset(m->ram, 0, sizeof(m->ram));
        memset(m->sram, 0, sizeof(m->sram));
        for (int i = 0; i < ELK_SLOT_COUNT; i++)
        {
            if (m->slot_kind[i] >= 2u)
            {
                /* Lock registers do not survive power off. */
                m->slot_kind[i] = (m->lock_on & (1u << i)) != 0u ? 3u
                                  : aqr_bank(m, i) != 0   ? 4u
                                                          : 2u;
            }
            if (m->slot_kind[i] >= 2u && (m->slot_nv & (1u << i)) == 0u)
            {
                memset(m->slot[i], 0, ELK_ROM_SIZE);
            }
            else if (m->open_from[i] < ELK_ROM_SIZE)
            {
                memset(m->slot[i] + m->open_from[i], 0,
                       ELK_ROM_SIZE - m->open_from[i]);
            }
        }
        for (int i = 0; i < 2; i++)
        {
            aqr_t *q = &m->aqr[i];

            if (q->first != 0u)
            {
                q->reg = 0;
                if ((m->slot_nv & (1u << (q->first - 1))) == 0u)
                {
                    memset(q->store, 0, AQR_SIZE);
                }
                aqr_load(q, m->slot[q->first - 1]);
            }
        }
        acorn_text_reset(&m->text);
        elk_ula_reset(&m->ula, 1);
        memset(m->keys, 0, sizeof(m->keys));
        memset(m->ghost, 0, sizeof(m->ghost));
        keyq_init(&m->keyq, m->keyq_ev, KEY_EVENTS, KEY_EVENTS);
    }
    else
    {
        elk_ula_reset(&m->ula, 0);
    }
    m->snd_on = 0;
    m->line = 0;
    m->lt = 0;
    m->drawn_x = 0;
    line_start(m);
    m->cpu = qe6502_setup(qe6502_model_nmos);
    m->tick = qe6502_restart(&m->cpu);
    m->cpu_active = 1;
    m->last_irq = -1;
    m->last_nmi = -1;
    elk_exp_reset(&m->exp, kind == BBC_MACHINE_RESET_COLD);
    if (m->tube != NULL)
    {
        /* The Plus 1 support ROM keeps the AP5's Tube switch in bit 5 of
         * its workspace byte; a cold reset clears RAM, so set it again. */
        if (kind == BBC_MACHINE_RESET_COLD)
        {
            m->ram[0x0D6D] |= 0x20u;
        }
        tube_reset(m->tube);
        tube_rebase(m->tube, m->cycles);
        m->tube_due = TUBE_STEP;
    }
    if (kind == BBC_MACHINE_RESET_COLD && m->exp.sd.kind == ELK_SD_128)
    {
        m->exp.sd.lock = 0;
        sd128_lock(m);
    }
    m->mrb_mapped = 1;
    m->text_pending = 0;
    m->fetch_in_mos = 1;
    m->field_goal = 0;
    if (m->dbg != NULL)
    {
        acorn_debug_on_reset(m->dbg);
    }
}

static uint8_t debug_peek(void *user, uint16_t addr)
{
    return elk_machine_peek_memory((const elk_machine_t *)user, addr);
}

static void debug_context(const elk_machine_t *m, uint16_t pc,
                          acorn_debug_ctx_t *c)
{
    c->pc = pc;
    c->a = qe6502_get_a(&m->cpu);
    c->x = qe6502_get_x(&m->cpu);
    c->y = qe6502_get_y(&m->cpu);
    c->s = qe6502_get_s(&m->cpu);
    c->p = qe6502_get_p(&m->cpu);
    c->rom_slot = m->ula.rompage & 0x0F;
    c->user = (void *)m;
    c->peek = debug_peek;
}

/* The ordinary loop with the debugger's tests around each step. It runs until
 * the cycle count reaches end, or, when goal is non-zero, the field count
 * reaches goal. A stop leaves m->tick at the fetch of the instruction it
 * stopped before. Returns 1 on a stop. */
static int debug_loop(elk_machine_t *m, uint64_t end, uint32_t goal,
                      acorn_stop_t *stop)
{
    acorn_debug_t *d = m->dbg;
    acorn_debug_ctx_t ctx;

    for (;;)
    {
        int stopped = 0;
        qe6502_tick_t tick = m->tick;

        if (goal != 0u ? (int32_t)(m->field_count - goal) >= 0
                       : m->cycles >= end)
        {
            return 0;
        }
        if (qe6502_is_jammed(tick) != 0u)
        {
            debug_context(m, qe6502_get_pc(&m->cpu), &ctx);
            stopped = acorn_debug_at_jam(d, ctx.pc);
        }
        else if (qe6502_is_fetch(tick) != 0u)
        {
            d->last_fetch_pc = tick.address;
            if (acorn_debug_fetch_maybe(d, tick.address) != 0)
            {
                debug_context(m, tick.address, &ctx);
                stopped = acorn_debug_at_fetch(d, &ctx);
            }
            else if (acorn_debug_records(d) != 0)
            {
                ctx.pc = tick.address;
                ctx.rom_slot = m->ula.rompage & 0x0F;
                if (d->trace_on != 0)
                {
                    debug_context(m, tick.address, &ctx);
                }
                acorn_debug_record_fetch(d, &ctx);
            }
        }
        else if (d->watching != 0)
        {
            if (qe6502_is_write(tick) != 0u)
            {
                if (acorn_debug_write_maybe(d, tick.address) != 0)
                {
                    debug_context(m, d->last_fetch_pc, &ctx);
                    acorn_debug_watch_hit(d, &ctx, tick.address, 1, tick.bus);
                }
            }
            else if (acorn_debug_read_maybe(d, tick.address) != 0)
            {
                debug_context(m, d->last_fetch_pc, &ctx);
                acorn_debug_watch_hit(d, &ctx, tick.address, 0,
                                      elk_machine_peek_memory(m, tick.address));
            }
        }
        if (stopped != 0)
        {
            if (stop != NULL)
            {
                *stop = d->stop;
            }
            return 1;
        }
        step_cpu(m, 1);
    }
}

uint64_t elk_machine_run_debug(elk_machine_t *m, uint64_t cycles,
                               acorn_stop_t *stop)
{
    uint64_t start;

    if (stop != NULL)
    {
        stop->reason = ACORN_STOP_NONE;
    }
    if (m == NULL || m->cpu_active == 0)
    {
        return 0;
    }
    start = m->cycles;
    if (m->dbg == NULL)
    {
        elk_machine_run_cycles(m, cycles);
        return m->cycles - start;
    }
    debug_loop(m, start + cycles, 0, stop);
    return m->cycles - start;
}

int elk_machine_hw_state(const elk_machine_t *m, acorn_hw_reg_t *out)
{
    int n = 0;

    if (m == NULL)
    {
        return 0;
    }
    n = acorn_hw_add(out, n, "ula", "status", m->ula.status);
    n = acorn_hw_add(out, n, "ula", "enable", m->ula.enable);
    n = acorn_hw_add(out, n, "ula", "comms", m->ula.comms);
    n = acorn_hw_add(out, n, "ula", "mode", m->ula.mode);
    n = acorn_hw_add(out, n, "ula", "motor", m->ula.motor);
    n = acorn_hw_add(out, n, "ula", "caps", m->ula.caps_led);
    n = acorn_hw_add(out, n, "ula", "divider", m->ula.divider);
    n = acorn_hw_add(out, n, "ula", "start", m->ula.start);
    n = acorn_hw_add(out, n, "ula", "addr", m->ula.addr);
    for (unsigned i = 0; i < 8; i++)
    {
        char name[4];

        n = acorn_hw_add(out, n, "ula", acorn_hw_index(name, 'p', i), m->ula.palette[i]);
    }
    n = acorn_hw_add(out, n, "paging", "rompage", m->ula.rompage);
    n = acorn_hw_add(out, n, "paging", "expansions", m->exp.flags);
    for (unsigned i = 0; i < ELK_SLOT_COUNT; i++)
    {
        char name[4];

        n = acorn_hw_add(out, n, "paging", acorn_hw_index(name, 's', i), m->slot_kind[i]);
    }
    return n;
}

int elk_machine_set_reg(elk_machine_t *m, int reg, uint16_t value)
{
    if (m == NULL)
    {
        return -1;
    }
    switch (reg)
    {
    case ACORN_REG_A: qe6502_set_a(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_X: qe6502_set_x(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_Y: qe6502_set_y(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_S: qe6502_set_s(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_P: qe6502_set_p(&m->cpu, (uint8_t)value); break;
    case ACORN_REG_PC:
        /* Restart the fetch at the new address. */
        m->tick = qe6502_goto(&m->cpu, value);
        break;
    default: return -1;
    }
    return 0;
}

void elk_machine_debug_context(const elk_machine_t *m, acorn_debug_ctx_t *ctx)
{
    debug_context(m, m->tick.address, ctx);
}

acorn_debug_t *elk_machine_debug_enable(elk_machine_t *m)
{
    if (m != NULL && m->dbg == NULL)
    {
        m->dbg = (acorn_debug_t *)malloc(sizeof(*m->dbg));
        if (m->dbg != NULL)
        {
            acorn_debug_init(m->dbg);
        }
    }
    return m != NULL ? m->dbg : NULL;
}

void elk_machine_debug_disable(elk_machine_t *m)
{
    if (m != NULL)
    {
        acorn_debug_free(m->dbg);
        m->dbg = NULL;
        m->field_goal = 0;
    }
}

acorn_debug_t *elk_machine_debug(const elk_machine_t *m)
{
    return m != NULL ? m->dbg : NULL;
}

void elk_machine_run_cycles(elk_machine_t *m, uint64_t cycles)
{
    uint64_t end;

    if (m == NULL || m->cpu_active == 0)
    {
        return;
    }
    end = m->cycles + cycles;
    if (m->dbg != NULL && acorn_debug_armed(m->dbg))
    {
        debug_loop(m, end, 0, NULL);
        return;
    }
    if (m->cpu_ratio > 1u)
    {
        run_overclocked(m, end, 0);
        return;
    }
    while (m->cycles < end)
    {
        step_cpu(m, 1);
    }
}

int elk_machine_run_field_debug(elk_machine_t *m, acorn_stop_t *stop)
{
    if (stop != NULL)
    {
        stop->reason = ACORN_STOP_NONE;
    }
    if (m == NULL || m->cpu_active == 0)
    {
        return 1;
    }
    if (m->dbg == NULL || (!acorn_debug_armed(m->dbg) && m->field_goal == 0u))
    {
        elk_machine_run_field(m);
        return 1;
    }
    if (m->field_goal == 0u)
    {
        m->field_goal = m->field_count + 1u;
    }
    if (debug_loop(m, 0, m->field_goal, stop) != 0)
    {
        return 0;
    }
    m->field_goal = 0;
    return 1;
}

void elk_machine_run_field(elk_machine_t *m)
{
    uint32_t field;

    if (m == NULL || m->cpu_active == 0)
    {
        return;
    }
    if (m->dbg != NULL && acorn_debug_armed(m->dbg))
    {
        (void)elk_machine_run_field_debug(m, NULL);
        return;
    }
    m->field_goal = 0;
    field = m->field_count;
    if (m->cpu_ratio > 1u)
    {
        run_overclocked(m, 0, 1);
        return;
    }
    while (m->field_count == field)
    {
        step_cpu(m, 1);
    }
}

uint64_t elk_machine_cycles(const elk_machine_t *m)
{
    return m != NULL ? m->cycles : 0;
}

uint32_t elk_machine_field_count(const elk_machine_t *m)
{
    return m != NULL ? m->field_count : 0;
}

void elk_machine_render(const elk_machine_t *m, bbc_frame_t *frame)
{
    bbc_frame_geom_t saved;

    bbc_frame_begin(frame, &saved);
    frame->width = ELK_LINE_PIXELS;
    frame->height = ELK_ACTIVE_LINES;
    frame->line_repeat = 2;
    frame->teletext = 0;
    for (unsigned y = 0; y < ELK_ACTIVE_LINES; y++)
    {
        uint8_t *dst = frame->pixels + (size_t)y * ELK_LINE_PIXELS;
        const uint8_t *src = m->plane[y];

        if (!acorn_bytes_equal(dst, src, ELK_LINE_PIXELS))
        {
            memcpy(dst, src, ELK_LINE_PIXELS);
            bbc_frame_mark_row(frame, y);
        }
    }
    bbc_frame_end(frame, &saved, 0);
}

size_t elk_machine_take_audio(elk_machine_t *m, int16_t *out, size_t cap)
{
    return m != NULL ? audio_ring_take(&m->audio, out, cap) : 0;
}

int elk_machine_load_system_rom(elk_machine_t *m, const uint8_t *data,
                                size_t size)
{
    if (m == NULL || (size != ELK_ROM_SIZE && size != ELK_SYSTEM_ROM_SIZE))
    {
        return -1;
    }
    if (size == ELK_SYSTEM_ROM_SIZE)
    {
        memcpy(m->basic, data, ELK_ROM_SIZE);
        data += ELK_ROM_SIZE;
    }
    memcpy(m->os, data, ELK_ROM_SIZE);
    m->have_os = 1;
    return 0;
}

int elk_machine_has_system_rom(const elk_machine_t *m)
{
    return m != NULL && m->have_os != 0;
}

int elk_machine_set_slot_rom(elk_machine_t *m, int slot, const uint8_t *data,
                             size_t size)
{
    if (m == NULL || slot < 0 || slot >= ELK_SLOT_COUNT || size == 0u ||
        size > ELK_ROM_SIZE)
    {
        return -1;
    }
    if (slot == 8 || slot == 9)
    {
        return -1;
    }
    if (slot == 10 || slot == 11)
    {
        memset(m->basic, 0xFF, sizeof(m->basic));
        memcpy(m->basic, data, size);
        return 0;
    }
    /* A smaller ROM leaves its upper address lines unconnected and repeats. */
    memset(m->slot[slot], 0xFF, ELK_ROM_SIZE);
    if (size == ELK_ROM_SIZE / 2u)
    {
        memcpy(m->slot[slot], data, size);
        memcpy(m->slot[slot] + size, data, size);
    }
    else
    {
        memcpy(m->slot[slot], data, size);
    }
    m->slot_kind[slot] = 1;
    return 0;
}

void elk_machine_set_slot_ram(elk_machine_t *m, int slot)
{
    if (m != NULL && slot >= 0 && slot < ELK_SLOT_COUNT && slot != 8 &&
        slot != 9 && slot != 10 && slot != 11)
    {
        memset(m->slot[slot], 0, ELK_ROM_SIZE);
        m->slot_kind[slot] = 2;
    }
}

void elk_machine_set_slot_lock(elk_machine_t *m, int slot, int locked)
{
    if (m == NULL || slot < 0 || slot >= ELK_SLOT_COUNT)
    {
        return;
    }
    lock_bank(m, slot, locked);
    if (locked != 0)
    {
        m->lock_on |= (uint16_t)(1u << slot);
    }
    else
    {
        m->lock_on &= (uint16_t)~(1u << slot);
    }
}

int elk_machine_slot_locked(const elk_machine_t *m, int slot)
{
    return m != NULL && slot >= 0 && slot < ELK_SLOT_COUNT &&
           m->slot_kind[slot] == 3u;
}

void elk_machine_set_abr(elk_machine_t *m, int socket, int first_slot)
{
    if (m != NULL && (socket == 0 || socket == 1))
    {
        m->abr[socket] = (uint8_t)(first_slot + 1);
    }
}

int elk_machine_set_aqr(elk_machine_t *m, int socket, int first_slot)
{
    if (m == NULL || (socket != 0 && socket != 1) || first_slot < 0 ||
        first_slot + 1 >= ELK_SLOT_COUNT ||
        aqr_fit(&m->aqr[socket], first_slot) != 0)
    {
        return -1;
    }
    for (int i = 0; i < 2; i++)
    {
        if (m->slot_kind[first_slot + i] == 2u)
        {
            m->slot_kind[first_slot + i] = 4u;
        }
    }
    aqr_load(&m->aqr[socket], m->slot[first_slot]);
    return 0;
}

uint16_t elk_machine_nv_banks(const elk_machine_t *m)
{
    uint16_t banks = 0;

    for (int slot = 0; m != NULL && slot < ELK_SLOT_COUNT; slot++)
    {
        if ((m->slot_nv & (1u << slot)) != 0u && m->slot_kind[slot] >= 2u)
        {
            banks |= (uint16_t)(1u << slot);
        }
    }
    return banks;
}

size_t elk_machine_nv_read(const elk_machine_t *m, uint8_t *out, size_t cap)
{
    size_t n = 0;

    for (int slot = 0; m != NULL && slot < ELK_SLOT_COUNT; slot++)
    {
        if ((m->slot_nv & (1u << slot)) != 0u && m->slot_kind[slot] >= 2u)
        {
            if (out != NULL && n + ELK_ROM_SIZE <= cap)
            {
                memcpy(out + n, m->slot[slot], ELK_ROM_SIZE);
            }
            n += ELK_ROM_SIZE;
        }
    }
    for (int i = 0; m != NULL && i < 2; i++)
    {
        if (m->aqr[i].first != 0u &&
            (m->slot_nv & (1u << (m->aqr[i].first - 1))) != 0u)
        {
            if (out != NULL && n + AQR_SIZE <= cap)
            {
                memcpy(out + n, m->aqr[i].store, AQR_SIZE);
            }
            n += AQR_SIZE;
        }
    }
    return n;
}

int elk_machine_nv_write(elk_machine_t *m, const uint8_t *data, size_t size)
{
    size_t n = 0;

    if (m == NULL || size != elk_machine_nv_read(m, NULL, 0))
    {
        return -1;
    }
    for (int slot = 0; slot < ELK_SLOT_COUNT; slot++)
    {
        if ((m->slot_nv & (1u << slot)) != 0u && m->slot_kind[slot] >= 2u)
        {
            memcpy(m->slot[slot], data + n, ELK_ROM_SIZE);
            n += ELK_ROM_SIZE;
        }
    }
    for (int i = 0; i < 2; i++)
    {
        if (m->aqr[i].first != 0u &&
            (m->slot_nv & (1u << (m->aqr[i].first - 1))) != 0u)
        {
            memcpy(m->aqr[i].store, data + n, AQR_SIZE);
            aqr_load(&m->aqr[i], m->slot[m->aqr[i].first - 1]);
            n += AQR_SIZE;
        }
    }
    return 0;
}

void elk_machine_set_slot_nv(elk_machine_t *m, int slot, int nv)
{
    if (m == NULL || slot < 0 || slot >= ELK_SLOT_COUNT)
    {
        return;
    }
    if (nv != 0)
    {
        m->slot_nv |= (uint16_t)(1u << slot);
    }
    else
    {
        m->slot_nv &= (uint16_t)~(1u << slot);
    }
}

/* Keyboard ----------------------------------------------------------------*/

static void queue_key(elk_machine_t *m, uint64_t due, int key, int down)
{
    if (keyq_full(&m->keyq))
    {
        return;
    }
    if (due < m->ev_last_due)
    {
        due = m->ev_last_due;
    }
    if (down != 0)
    {
        m->pressed_at[key] = due;
    }
    else if (due < m->pressed_at[key] + KEY_HOLD)
    {
        due = m->pressed_at[key] + KEY_HOLD;
    }
    m->ev_last_due = due;
    (void)keyq_push(&m->keyq, due, key, down);
}

int elk_machine_key(elk_machine_t *m, int key, int down)
{
    if (m == NULL)
    {
        return -1;
    }
    if (key == ELK_KEY_BREAK)
    {
        if (down != 0)
        {
            elk_machine_reset(m, BBC_MACHINE_RESET_BREAK);
        }
        return 0;
    }
    if (key < 0 || key >= ELK_KEY_COUNT)
    {
        return -1;
    }
    queue_key(m, m->cycles, key, down);
    return 0;
}

int elk_machine_key_named(elk_machine_t *m, const char *name, int down)
{
    int key = elk_key_by_name(name);

    if (key == ELK_KEY_NONE)
    {
        return -1;
    }
    if (down != 0 && key != ELK_KEY_BREAK && m != NULL)
    {
        /* A named key press from a script is a tap, as on the BBC. */
        uint64_t at = m->ev_last_due > m->cycles ? m->ev_last_due : m->cycles;

        queue_key(m, at, key, 1);
        queue_key(m, at + KEY_HOLD, key, 0);
        m->ev_last_due += KEY_GAP;
        return 0;
    }
    return elk_machine_key(m, key, down);
}

int elk_machine_type_text(elk_machine_t *m, const char *text)
{
    uint64_t at;

    if (m == NULL || text == NULL)
    {
        return -1;
    }
    at = m->ev_last_due > m->cycles ? m->ev_last_due : m->cycles;
    for (size_t i = 0; text[i] != '\0'; i++)
    {
        int shift;
        int key = elk_key_by_char(text[i], &shift);
        int upper = text[i] >= 'A' && text[i] <= 'Z';
        int lower = text[i] >= 'a' && text[i] <= 'z';

        if (lower != 0)
        {
            key = elk_key_by_char((char)(text[i] - 'a' + 'A'), &shift);
        }
        if (key == ELK_KEY_NONE)
        {
            continue;
        }
        /* With caps lock on a bare letter key types a capital. */
        if (upper != 0)
        {
            shift = m->ula.caps_led == 0;
        }
        else if (lower != 0)
        {
            shift = m->ula.caps_led != 0;
        }
        if (shift != 0)
        {
            queue_key(m, at, ELK_KEY_SHIFT, 1);
            at += KEY_SHIFT_LEAD;
        }
        queue_key(m, at, key, 1);
        at += KEY_HOLD;
        queue_key(m, at, key, 0);
        if (shift != 0)
        {
            queue_key(m, at, ELK_KEY_SHIFT, 0);
        }
        at += KEY_GAP;
    }
    return 0;
}

int elk_machine_keys_pending(const elk_machine_t *m)
{
    return m != NULL && keyq_pending(&m->keyq);
}

int elk_machine_key_number(const char *name)
{
    int key = name != NULL ? elk_key_by_name(name) : ELK_KEY_NONE;

    return key >= 0 ? key : -1;
}

int elk_machine_key_down(const elk_machine_t *m, int key)
{
    return m != NULL && key >= 0 && key < ELK_KEY_COUNT &&
           ((m->keys[(unsigned)key >> 2] | m->ghost[(unsigned)key >> 2]) &
            (1u << (key & 3))) != 0u;
}

uint32_t elk_machine_disc_commands(const elk_machine_t *m)
{
    if (m == NULL)
    {
        return 0u;
    }
    return m->exp.wdc.commands +
           (m->exp.sd.spi.card_attached != 0   ? m->exp.sd.spi.card.io_count
            : m->exp.ap5.card_attached != 0 ? m->exp.ap5.card.io_count
                                            : 0u);
}

int elk_machine_caps_led(const elk_machine_t *m)
{
    return m != NULL && m->ula.caps_led != 0;
}

void elk_machine_status(const elk_machine_t *m, acorn_status_t *out)
{
    const elk_exp_t *e;

    memset(out, 0, sizeof *out);
    if (m == NULL)
    {
        return;
    }
    e = &m->exp;
    out->has = ACORN_STATUS_HAS_CAPS | ACORN_STATUS_HAS_TAPE;
    out->caps = m->ula.caps_led != 0;
    out->tape_motor = m->ula.motor != 0;
    out->tape_pos_x10 = ACORN_STATUS_TAPE_NONE;
    if (m->tape.src != NULL && tape_src_length(m->tape.src) != 0u)
    {
        out->tape_pos_x10 = (uint16_t)((tape_src_position(m->tape.src) * 1000u) /
                                       tape_src_length(m->tape.src));
    }
    if ((e->flags & (ELK_EXP_PLUS1 | ELK_EXP_PLUS3)) != 0u)
    {
        out->has |= ACORN_STATUS_HAS_JOY;
    }
    if ((e->flags & ELK_EXP_PLUS3) != 0u)
    {
        for (int d = 0; d < WD1770_DRIVES; d++)
        {
            const wd1770_drive_t *dr = &e->wdc.drive[d];

            out->has |= ACORN_STATUS_HAS_DRIVE0 << d;
            out->drive[d].loaded = dr->data != NULL;
            out->drive[d].track = (uint8_t)dr->head;
            out->drive[d].side = (uint8_t)(e->wdc.side != 0);
            out->drive[d].motor = e->wdc.motor != 0 && e->wdc.unit == d;
            out->drive[d].io_count = e->wdc.io_count[d];
            out->drive[d].io_write = e->wdc.io_write[d];
        }
    }
    if (e->sd.spi.card_attached != 0 || e->ap5.card_attached != 0)
    {
        const sdcard_t *c = e->sd.spi.card_attached != 0 ? &e->sd.spi.card
                                                         : &e->ap5.card;

        out->has |= ACORN_STATUS_HAS_MMC;
        out->mmc_loaded = 1;
        out->mmc_io_count = c->io_count;
        out->mmc_write = c->io_write;
    }
}

/* Inspection --------------------------------------------------------------*/

void elk_machine_text_snapshot(const elk_machine_t *m, char *out, size_t cap)
{
    if (m != NULL)
    {
        acorn_text_snapshot(&m->text, out, cap);
    }
    else if (cap > 0u)
    {
        out[0] = '\0';
    }
}

int elk_machine_text_contains(const elk_machine_t *m, const char *text)
{
    return m != NULL && acorn_text_contains(&m->text, text);
}

uint8_t elk_machine_peek_memory(const elk_machine_t *m, uint16_t addr)
{
    return m != NULL ? mem_read((elk_machine_t *)m, addr, 0) : 0xFFu;
}

static uint8_t *elk_space_array(const elk_machine_t *m, acorn_space_t space,
                                int bank, size_t *size, int *rom)
{
    *rom = 0;
    *size = ELK_ROM_SIZE;
    switch (space)
    {
    case ACORN_SPACE_RAM:
        *size = sizeof(m->ram);
        return bank == 0 ? (uint8_t *)m->ram
                         : bank == 1 ? (uint8_t *)m->sram : NULL;
    case ACORN_SPACE_ROM:
        if (bank < 0 || bank >= ELK_SLOT_COUNT)
        {
            return NULL;
        }
        if (bank == 10 || bank == 11)
        {
            *rom = 1;
            return (uint8_t *)m->basic;
        }
        if (m->slot_kind[bank] == 0u)
        {
            return NULL;
        }
        *rom = m->slot_kind[bank] == 1u;
        return (uint8_t *)m->slot[bank];
    case ACORN_SPACE_MOS:
        *rom = 1;
        return bank == 0 ? (uint8_t *)m->os : NULL;
    default:
        return NULL;
    }
}

int elk_machine_peek(const elk_machine_t *m, acorn_space_t space, int bank,
                     uint32_t addr, uint8_t *out, size_t len)
{
    size_t size;
    int rom;
    const uint8_t *array;

    if (m == NULL || out == NULL)
    {
        return -1;
    }
    if (space == ACORN_SPACE_CPU)
    {
        if (bank != 0 || (size_t)addr + len > 0x10000u)
        {
            return -1;
        }
        for (size_t i = 0; i < len; i++)
        {
            out[i] = elk_machine_peek_memory(m, (uint16_t)(addr + i));
        }
        return 0;
    }
    if (space == ACORN_SPACE_IO)
    {
        if (bank != 0 || addr < 0xFC00u || (size_t)addr + len > 0xFF00u)
        {
            return -1;
        }
        for (size_t i = 0; i < len; i++)
        {
            out[i] = elk_machine_peek_memory(m, (uint16_t)(addr + i));
        }
        return 0;
    }
    array = elk_space_array(m, space, bank, &size, &rom);
    if (array == NULL || (size_t)addr + len > size)
    {
        return -1;
    }
    memcpy(out, array + addr, len);
    return 0;
}

int elk_machine_poke(elk_machine_t *m, acorn_space_t space, int bank,
                     uint32_t addr, const uint8_t *in, size_t len)
{
    size_t size;
    int rom;
    uint8_t *array;

    if (m == NULL || in == NULL)
    {
        return -1;
    }
    if (space == ACORN_SPACE_CPU)
    {
        if (bank != 0 || (size_t)addr + len > 0x10000u)
        {
            return -1;
        }
        for (size_t i = 0; i < len; i++)
        {
            mem_write(m, (uint16_t)(addr + i), in[i]);
        }
        return 0;
    }
    array = elk_space_array(m, space, bank, &size, &rom);
    if (array == NULL || rom != 0 || (size_t)addr + len > size)
    {
        return -1;
    }
    memcpy(array + addr, in, len);
    return 0;
}

uint16_t elk_machine_pc(const elk_machine_t *m)
{
    return m != NULL ? qe6502_get_pc(&m->cpu) : 0;
}

int elk_machine_jammed(const elk_machine_t *m)
{
    return m != NULL && qe6502_is_jammed(m->tick) != 0u;
}

uint8_t elk_machine_s(const elk_machine_t *m)
{
    return m != NULL ? qe6502_get_s(&m->cpu) : 0;
}

/* Expansions --------------------------------------------------------------*/

void elk_machine_set_expansions(elk_machine_t *m, unsigned flags)
{
    if (m != NULL)
    {
        m->exp.flags = flags;
        elk_exp_refresh(&m->exp);
    }
}

int elk_machine_attach_mmb(elk_machine_t *m, const mmc_backing_t *backing,
                           int writable)
{
    if (m == NULL || backing == NULL)
    {
        return -1;
    }
    m->exp.irq_due = 0;
    return m->exp.sd.kind != ELK_SD_NONE
               ? elk_sd_attach_card(&m->exp.sd, backing, writable)
               : elk_ap5_attach_card(&m->exp.ap5, backing, writable);
}

void elk_machine_detach_mmb(elk_machine_t *m)
{
    if (m != NULL)
    {
        elk_ap5_detach_card(&m->exp.ap5);
        elk_sd_detach_card(&m->exp.sd);
        m->exp.irq_due = 0;
    }
}

void elk_machine_set_top_ram(elk_machine_t *m, int slot, unsigned from)
{
    if (m != NULL && slot >= 0 && slot < ELK_SLOT_COUNT && from < ELK_ROM_SIZE)
    {
        if (m->slot_kind[slot] == 0u)
        {
            memset(m->slot[slot], 0xFF, ELK_ROM_SIZE);
            m->slot_kind[slot] = 1u;
        }
        m->open_from[slot] = (uint16_t)from;
    }
}

void elk_machine_set_sd(elk_machine_t *m, int kind)
{
    if (m != NULL)
    {
        m->exp.sd.kind = (elk_sd_kind_t)kind;
        if (m->exp.sd.kind == ELK_SD_128)
        {
            sd128_lock(m);
        }
    }
}

int elk_machine_insert_disc(elk_machine_t *m, int drive, uint8_t *data,
                            size_t size, int sides, bbc_disc_layout_t layout,
                            int writable)
{
    if (m == NULL)
    {
        return -1;
    }
    disc_image_t img;
    int tracks = disc_open_tracks(&img, data, size);

    if (tracks < 0)
    {
        return -1;
    }
    if (tracks == 0)
    {
        return wd1770_insert_image(&m->exp.wdc, drive, &img, writable);
    }
    return wd1770_insert_layout(&m->exp.wdc, drive, data, size, sides,
                                layout != BBC_DISC_DFS, writable);
}

const uint8_t *elk_machine_disc_image(const elk_machine_t *m, int drive,
                                      size_t *size, int *adfs)
{
    if (m == NULL || drive < 0 || drive >= 2)
    {
        return NULL;
    }
    *adfs = m->exp.wdc.drive[drive].mfm != 0;
    *size = m->exp.wdc.drive[drive].img.size;
    return m->exp.wdc.drive[drive].img.data;
}

int elk_machine_disc_head(const elk_machine_t *m, int drive, uint8_t head[512],
                          int *adfs)
{
    const disc_image_t *img;

    if (m == NULL || drive < 0 || drive >= 2)
    {
        return 0;
    }
    img = &m->exp.wdc.drive[drive].img;
    *adfs = img->enc == DISC_MFM;
    if (img->data == NULL)
    {
        return 0;
    }
    return disc_image_head(img, head) == 0 ? 1 : -1;
}

void elk_machine_set_disc_spare(elk_machine_t *m, int drive, uint8_t *buf,
                                size_t cap)
{
    if (m != NULL)
    {
        wd1770_set_spare(&m->exp.wdc, drive, buf, cap, disc_hfe_convert);
    }
}

void elk_machine_eject_disc(elk_machine_t *m, int drive)
{
    if (m != NULL)
    {
        wd1770_eject(&m->exp.wdc, drive);
    }
}

int elk_machine_take_disc_dirty(elk_machine_t *m, int drive)
{
    return m != NULL ? wd1770_take_dirty(&m->exp.wdc, drive) : 0;
}

int elk_machine_set_cartridge(elk_machine_t *m, int socket, const uint8_t *data,
                              size_t size)
{
    int base = socket == 1 ? 2 : 0;

    if (m == NULL || (socket != 0 && socket != 1) ||
        (size != ELK_ROM_SIZE && size != 2u * ELK_ROM_SIZE))
    {
        return -1;
    }
    if (elk_machine_set_slot_rom(m, base, data, ELK_ROM_SIZE) != 0)
    {
        return -1;
    }
    return elk_machine_set_slot_rom(
        m, base + 1, size == ELK_ROM_SIZE ? data : data + ELK_ROM_SIZE,
        ELK_ROM_SIZE);
}

void elk_machine_set_stick(elk_machine_t *m, int port, const joy_stick_t *stick)
{
    if (m != NULL && (port == 0 || port == 1))
    {
        m->exp.stick[port] = *stick;
    }
}

const uint8_t *elk_machine_printer_bytes(const elk_machine_t *m, size_t *size)
{
    *size = m != NULL ? m->exp.printer_size : 0;
    return m != NULL ? m->exp.printer : NULL;
}

size_t elk_machine_printer_strobes(const elk_machine_t *m)
{
    return m != NULL ? m->exp.printer_strobes : 0;
}

/* Cassette ----------------------------------------------------------------*/

int elk_machine_load_tape(elk_machine_t *m, const uint8_t *data, size_t size,
                          char *err, size_t errcap)
{
    return m != NULL && data != NULL
               ? elk_tape_load(&m->tape, data, size, err, errcap)
               : -1;
}

void elk_machine_set_tape(elk_machine_t *m, tape_src_t *src)
{
    elk_tape_set(&m->tape, src);
}

const uint8_t *elk_machine_tape_saved(const elk_machine_t *m, size_t *len)
{
    return elk_tape_saved(&m->tape, len);
}

void elk_machine_tape_saved_done(elk_machine_t *m)
{
    elk_tape_saved_done(&m->tape);
}

void elk_machine_tape_rewind(elk_machine_t *m)
{
    elk_tape_rewind(&m->tape);
}

const tape_src_t *elk_machine_tape(const elk_machine_t *m)
{
    return m->tape.src;
}

int elk_machine_cassette_motor(const elk_machine_t *m)
{
    return m != NULL && m->ula.motor != 0;
}

const uint64_t *elk_machine_tape_output(const elk_machine_t *m, size_t *count,
                                        int *initial_level,
                                        uint64_t *duration_ticks)
{
    return elk_tape_output(&m->tape, count, initial_level, duration_ticks);
}

/* Turbo boards ------------------------------------------------------------*/

void elk_machine_set_board(elk_machine_t *m, elk_board_t board, int option)
{
    if (m == NULL)
    {
        return;
    }
    m->board = board;
    m->mrb_mode = board == ELK_BOARD_MRB ? (option < 0 ? 0 : option > 2 ? 2
                                                                        : option)
                                         : 0;
    m->ostc_on = board == ELK_BOARD_OSTC && option != 0;
}

void elk_machine_set_key_ghosting(elk_machine_t *m, int on)
{
    if (m != NULL)
    {
        m->key_ghosting = on != 0;
        key_ghost_update(m);
    }
}

void elk_machine_set_unrestricted(elk_machine_t *m, int on)
{
    if (m != NULL)
    {
        m->unrestricted = on != 0;
    }
}
