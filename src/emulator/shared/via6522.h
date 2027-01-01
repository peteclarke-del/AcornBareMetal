#ifndef VIA6522_H
#define VIA6522_H

/* A 6522 VIA: registers, the two timers and the shift register, with CB1
 * and CB2 as a wire the machine can watch.
 *
 * Ports A and B, and the handshake that goes with them, differ from board to
 * board, so registers 0, 1 and F belong to the machine. Everything else is
 * here. The machine keeps time: it calls via6522_tick once per VIA cycle, or
 * brings the VIA to a cycle count with via6522_run_to, which gives the same
 * result and steps only the cycles that do more than count. */

#include <stdint.h>

typedef struct via6522 via6522_t;

struct via6522
{
    uint8_t orb, ora, ddrb, ddra, acr, pcr, ifr, ier;
    uint16_t t1_latch, t1_counter, t2_latch, t2_counter;
    uint8_t t1_running, t2_running;
    uint8_t t1_reload; /* free run: the latch loads on the next cycle */
    uint8_t ca1_in, ca2_in;  /* CA1 and CA2 as last seen */
    uint8_t ira_latch, irb_latch; /* port inputs held by ACR bits 0 and 1 */
    uint8_t ca2_out, cb2_pcr_out; /* the levels PCR output modes drive */
    uint8_t pulse;                /* bit 0 CA2, bit 1 CB2: low for one cycle */
    uint8_t pb6_in;    /* PB6 as last seen, for T2 pulse counting */
    uint8_t pb7_out;   /* the T1 output on PB7 while ACR bit 7 is set */
    /* Shift register: bits left in the current group, VIA cycles to the next
     * clock edge and per half clock, and the levels the VIA drives on CB1
     * and CB2 and sees from outside. clk_seen is the last CB1 wire level. */
    uint8_t sr, sr_count, sr_run;
    uint16_t sr_div, sr_half;
    uint8_t cb1_out, cb2_out, cb1_ext, cb2_ext, clk_seen;
    /* PB1 joins the CB1 wire as the clock when its direction bit is set. */
    uint8_t pb1_is_clock;
    /* The levels on port A (port_b 0) or port B (1) pins, taken when an
     * active CA1 or CB1 edge latches the input. Without it the output
     * register stands in. */
    uint8_t (*pins)(void *ctx, int port_b);
    void *pins_ctx;
    /* Called when a level feeding the wires may have changed. */
    void (*wires)(void *ctx);
    void *wires_ctx;
    /* VIA cycles run so far (via6522_run_to). Not register state: a reset
     * leaves the machine's clock alone. */
    uint64_t now;
};

/* Register state only: the wiring and the external levels are the machine's. */
void via6522_reset(via6522_t *v);

int via6522_sr_mode(const via6522_t *v);
/* CB1 is an output while the shift register runs on an internal clock. */
int via6522_cb1_driven(const via6522_t *v);
int via6522_cb1_level(const via6522_t *v);
int via6522_cb2_level(const via6522_t *v);
/* CA2 is an output while PCR bit 3 is set. */
int via6522_ca2_level(const via6522_t *v);
/* Port B as read: PB7 is the T1 output while ACR bit 7 is set. */
static inline uint8_t via6522_pb7_merge(const via6522_t *v, uint8_t pins)
{
    if ((v->acr & 0x80u) == 0u)
    {
        return pins;
    }
    return (uint8_t)((pins & 0x7Fu) | (v->pb7_out != 0u ? 0x80u : 0u));
}

static inline int via6522_irq(const via6522_t *v)
{
    return (v->ifr & v->ier & 0x7Fu) != 0u;
}

/* An outside source moves CB2: flags the interrupt on the edge PCR selects. */
void via6522_set_cb2(via6522_t *v, int level);
/* An outside source moves CA1 or CA2: flags the interrupt on the edge PCR
 * selects. A CA1 edge also latches port A when ACR bit 0 is set. */
void via6522_set_ca1(via6522_t *v, int level);
void via6522_set_ca2(via6522_t *v, int level);
/* The CPU reads or writes ORA (handshake 1) or IRA without handshake (0), or
 * ORB (is_write says which). These clear the CA1/CB1 flag and the CA2/CB2
 * flag unless PCR makes that line an independent interrupt, and start the
 * handshake or pulse output on CA2 (any access with handshake) and CB2
 * (writes only). */
void via6522_port_a_access(via6522_t *v, int handshake);
void via6522_port_b_access(via6522_t *v, int is_write);
/* The pulse output ends a cycle after it starts. */
void via6522_pulse_end(via6522_t *v);

/* A port read as the CPU sees it: the latched inputs where ACR holds them. */
uint8_t via6522_port_a_latched(const via6522_t *v, uint8_t value);
uint8_t via6522_port_b_latched(const via6522_t *v, uint8_t value);

/* An outside source moves PB6. With ACR bit 5 set each falling edge counts
 * T2 down; the flag rises when it passes zero. */
void via6522_set_pb6(via6522_t *v, int level);
/* An outside source moves CB1: flags the interrupt on the edge PCR selects. */
void via6522_set_cb1(via6522_t *v, int level);
/* Call after anything that may move the wires (ORB, DDRB, ACR, CB1). */
void via6522_wire_update(via6522_t *v);

/* Registers 2 to 9, A to E. 'effects' 0 reads without side effects. */
uint8_t via6522_read(via6522_t *v, unsigned reg, int effects);
void via6522_write(via6522_t *v, unsigned reg, uint8_t value);

/* The shift register while it runs on an internal clock. */
void via6522_sr_tick(via6522_t *v);

/* One VIA cycle: shift register, then T1 and T2. */
static inline void via6522_tick(via6522_t *v)
{
    if (v->pulse != 0u)
    {
        via6522_pulse_end(v);
    }
    if (v->sr_run != 0u)
    {
        via6522_sr_tick(v);
    }
    /* The counter runs N to 0, then reads 0xFFFF for a cycle as it
     * underflows and raises the flag. It keeps counting after a one-shot
     * has flagged; t1_running says whether the next underflow flags.
     * Free run reloads one cycle later, so the period is N + 2. */
    if (v->t1_reload != 0u)
    {
        v->t1_counter = v->t1_latch;
        v->t1_reload = 0u;
    }
    else if (v->t1_counter-- == 0u && v->t1_running != 0)
    {
        v->ifr |= 0x40u;
        if ((v->acr & 0x40u) != 0u)
        {
            v->t1_reload = 1u;
            v->pb7_out ^= 1u;
        }
        else
        {
            v->t1_running = 0;
            v->pb7_out = 1u;
        }
    }
    /* ACR bit 5 makes T2 count PB6 pulses (via6522_set_pb6). Otherwise it
     * counts down every cycle, flags once at zero and runs on. */
    if ((v->acr & 0x20u) == 0u)
    {
        v->t2_counter--;
        if (v->t2_counter == 0xFFFFu && v->t2_running != 0)
        {
            v->ifr |= 0x20u;
            v->t2_running = 0;
        }
    }
}

/* Whole cycles from now until the first one that does more than count the
 * timers down: a pulse end, a shift step, a T1 reload, a flag at an underflow.
 * UINT32_MAX when nothing can happen until the next access or edge. */
static inline uint32_t via6522_quiet(const via6522_t *v)
{
    uint32_t k = UINT32_MAX;

    if ((v->pulse | v->sr_run | v->t1_reload) != 0u)
    {
        return 0;
    }
    if (v->t1_running != 0)
    {
        k = (uint32_t)v->t1_counter;
    }
    if (v->t2_running != 0 && (v->acr & 0x20u) == 0u && (uint32_t)v->t2_counter < k)
    {
        k = (uint32_t)v->t2_counter;
    }
    return k;
}

/* Run the VIA until 'cycle' VIA cycles have passed since the machine's
 * clock began. A cycle in the past is a no-op. Every register access and
 * every outside edge calls this first, with the time it happens at. */
void via6522_run_to(via6522_t *v, uint64_t cycle);

/* The cycle count by which the next flag, level change or pulse end has
 * happened if the VIA is run to it; UINT64_MAX when none is pending. Nothing
 * the VIA drives or flags changes before the previous cycle. */
static inline uint64_t via6522_due(const via6522_t *v)
{
    uint32_t q = via6522_quiet(v);

    return q == UINT32_MAX ? UINT64_MAX : v->now + q + 1u;
}

#endif
