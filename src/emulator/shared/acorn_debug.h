#ifndef ACORN_DEBUG_H
#define ACORN_DEBUG_H

/* Breakpoint and watchpoint tables, and the condition language they share
 * with the control protocol's eval command. Pure data and logic: the machines
 * call the hit functions only from their debug run loops. */

#include <stddef.h>
#include <stdint.h>

#define ACORN_DEBUG_MAX_BREAKPOINTS 64
#define ACORN_DEBUG_MAX_WATCHPOINTS 16
#define ACORN_DEBUG_MAX_COND 192
#define ACORN_DEBUG_EXPR_NODES 96
#define ACORN_DEBUG_WATCH_RING 8

enum
{
    ACORN_DEBUG_OK = 0,
    ACORN_DEBUG_E_FULL = -1,  /* table full */
    ACORN_DEBUG_E_EXPR = -2,  /* condition does not parse */
    ACORN_DEBUG_E_NONE = -3,  /* no such id */
    ACORN_DEBUG_E_ARG = -4    /* bad address, length or kind */
};

/* What a condition can read: the registers at the stopping instruction and
 * the CPU's view of memory. */
typedef struct
{
    uint16_t pc;
    uint8_t a;
    uint8_t x;
    uint8_t y;
    uint8_t s;
    uint8_t p;
    int rom_slot; /* sideways slot paged at &8000, for bank breakpoints */
    uint16_t addr; /* watch conditions: the address touched (ADDR) */
    uint8_t value; /* the byte read or written (V) */
    uint8_t write; /* 1 for a write */
    void *user;
    uint8_t (*peek)(void *user, uint16_t addr);
} acorn_debug_ctx_t;

/* Condition language: A X Y S PC P, V and ADDR (the byte and the address of
 * the access a watch condition is judging; 0 in a breakpoint), @EXPR (the byte at EXPR), numbers,
 * ( ) ! ~ unary minus, + - & ^ | == != < > <= >= && ||; lowest to highest
 * binding: ||, &&, comparisons, |, ^, &, + -. A bare number starts with a
 * digit and is hex, as every address is; &1F, $1F and 0x1F are hex too and
 * #10 is decimal. Values are 32-bit unsigned; a condition holds when
 * non-zero. */
typedef struct
{
    uint8_t op;
    uint8_t left;
    uint8_t right;
    uint32_t value;
} acorn_expr_node_t;

typedef struct
{
    acorn_expr_node_t node[ACORN_DEBUG_EXPR_NODES];
    uint8_t count;
    uint8_t root;
} acorn_expr_t;

/* Returns 0, or the 1-based column of the first error. */
int acorn_expr_parse(const char *text, acorn_expr_t *out);
uint32_t acorn_expr_eval(const acorn_expr_t *e, const acorn_debug_ctx_t *ctx);

typedef struct
{
    int id; /* 0: slot free */
    uint16_t addr;
    int bank; /* sideways slot the address must be paged to, or -1 */
    uint8_t enabled;
    uint8_t temp; /* removed by the first hit */
    uint32_t hits;
    uint32_t ignore; /* hits still to skip */
    char cond[ACORN_DEBUG_MAX_COND];
    uint8_t has_cond;
    acorn_expr_t expr;
} acorn_breakpoint_t;

enum
{
    ACORN_WATCH_READ = 1,
    ACORN_WATCH_WRITE = 2
};

typedef struct
{
    int id;
    uint16_t addr;
    uint16_t len;
    uint8_t kind; /* ACORN_WATCH_* bits */
    uint8_t rom_only; /* count only accesses by code at &8000 and above */
    uint8_t log_only; /* record the hit, never stop the machine */
    int bank;
    uint8_t enabled;
    uint32_t hits;
    uint32_t ignore;
    char cond[ACORN_DEBUG_MAX_COND];
    uint8_t has_cond;
    acorn_expr_t expr;
} acorn_watchpoint_t;

/* A watch hit: the address touched, the instruction doing it, the value. */
typedef struct
{
    int id;
    uint16_t addr;
    uint16_t pc;
    uint8_t value;
    uint8_t write;
} acorn_watch_hit_t;

typedef enum
{
    ACORN_STOP_NONE,
    ACORN_STOP_PAUSE, /* a pause request */
    ACORN_STOP_STEP,  /* the step count ran out */
    ACORN_STOP_BP,    /* a breakpoint; id says which */
    ACORN_STOP_WATCH, /* a watchpoint; id, addr, wpc and value say which */
    ACORN_STOP_JAM    /* the CPU executed a jam opcode */
} acorn_stop_reason_t;

/* Why the machine stopped. pc is the instruction about to run, always at an
 * instruction boundary. */
typedef struct
{
    acorn_stop_reason_t reason;
    int id;
    uint16_t pc;
    uint16_t addr; /* watch: the address touched */
    uint16_t wpc;  /* watch: the instruction that touched it */
    uint8_t value; /* watch: the byte written, or read */
} acorn_stop_t;

/* CPU registers a debugger can write. */
enum
{
    ACORN_REG_A,
    ACORN_REG_X,
    ACORN_REG_Y,
    ACORN_REG_S,
    ACORN_REG_P,
    ACORN_REG_PC
};

enum
{
    ACORN_UNTIL_OVER = 1,
    ACORN_UNTIL_OUT = 2
};

#define ACORN_DEBUG_TRACE 1024      /* default trace ring size */
#define ACORN_DEBUG_TRACE_MIN 64
#define ACORN_DEBUG_TRACE_MAX 16384

/* Profile counters: the flat 64K address space, then 16 banks of the 16K at
 * &8000. */
#define ACORN_DEBUG_PROF_BANKS 16
#define ACORN_DEBUG_PROF_SLOTS (65536u + ACORN_DEBUG_PROF_BANKS * 16384u)

/* One executed instruction: the registers before it ran. */
typedef struct
{
    uint16_t pc;
    uint8_t a, x, y, s, p;
    uint8_t rom;
} acorn_trace_entry_t;

typedef struct acorn_debug
{
    uint8_t exec_bits[8192]; /* one bit per address: some breakpoint here */
    uint8_t read_bits[8192];
    uint8_t write_bits[8192];
    uint8_t watching;        /* some read or write bit is set */
    acorn_breakpoint_t bp[ACORN_DEBUG_MAX_BREAKPOINTS];
    acorn_watchpoint_t watch[ACORN_DEBUG_MAX_WATCHPOINTS];
    acorn_watch_hit_t ring[ACORN_DEBUG_WATCH_RING];
    uint32_t ring_count; /* hits recorded since the last clear */
    int next_id;         /* one counter for both tables, never reused */
    int active;          /* enabled entries plus run-control requests */
    int run_requests;    /* open run-control requests, counted in active */
    int extra_requests;  /* set by the machines for instruction trace */

    /* Run control, read by the machines' debug loops. */
    uint16_t last_fetch_pc; /* start of the instruction now executing */
    uint8_t skip_once;      /* the next fetch is the one the machine stopped at */
    uint8_t stepping;
    uint32_t step_left;
    uint8_t pause_request;
    uint8_t trace_on;       /* record every instruction in trace[] */
    uint32_t trace_count;   /* instructions recorded, not capped */
    acorn_trace_entry_t *trace; /* ring of trace_cap entries, made on first use */
    uint32_t trace_cap;         /* a power of two */
    uint8_t trace_range_on;     /* record only fetches in trace_lo..trace_hi */
    uint16_t trace_lo, trace_hi;
    uint8_t profile_on;     /* count executed addresses in prof[] */
    uint32_t *prof;         /* ACORN_DEBUG_PROF_SLOTS counters, made on first use */
    uint8_t prof_page[ACORN_DEBUG_PROF_SLOTS / 256u]; /* 256-counter pages with a count */
    uint64_t prof_total;    /* the sum of the counters */
    uint8_t prof_saturated; /* a counter reached 2^32 - 1 and stopped */
    uint8_t jam_reported;
    uint8_t until_kind;     /* 0, or UNTIL_OVER / UNTIL_OUT while it runs */
    uint16_t until_pc;      /* over: the instruction after the JSR */
    uint8_t until_s;        /* the stack pointer the frame was entered with */
    uint8_t watch_pending;  /* a watch hit waits for the next fetch */
    acorn_stop_t pending;   /* the waiting watch hit */
    acorn_stop_t stop;      /* the last stop */
} acorn_debug_t;

void acorn_debug_init(acorn_debug_t *d);

/* True when the machine must use its debug loop. */
static inline int acorn_debug_armed(const acorn_debug_t *d)
{
    return d != NULL && d->active != 0;
}

/* Frees a table made with malloc and init, and its trace and profile. */
void acorn_debug_free(acorn_debug_t *d);

/* Instruction trace: on arms the debug loop. The newest entries are kept.
 * Returns 0, or a negative error when the ring cannot be allocated. */
int acorn_debug_trace(acorn_debug_t *d, int on);
/* Resizes the ring (a power of two in the MIN..MAX range) and empties it. */
int acorn_debug_trace_size(acorn_debug_t *d, uint32_t entries);
/* Record only instructions fetched in lo..hi (inclusive); off records all. */
void acorn_debug_trace_range(acorn_debug_t *d, int on, uint16_t lo, uint16_t hi);

/* Execution profile: one counter per executed address, per sideways bank for
 * &8000..&BFFF. Off costs one flag test on the fetch path. Returns 0, or a
 * negative error when the counters cannot be allocated. */
int acorn_debug_profile(acorn_debug_t *d, int on);
void acorn_debug_profile_clear(acorn_debug_t *d);
/* Turns profiling off and releases the counters. */
void acorn_debug_profile_free(acorn_debug_t *d);
typedef struct
{
    uint16_t addr;
    int8_t bank; /* sideways slot, or -1 for the flat map */
    uint32_t count;
} acorn_profile_entry_t;
/* Instructions counted since the last clear. */
uint64_t acorn_debug_profile_total(const acorn_debug_t *d);
/* True when a counter stopped at 2^32 - 1: its row and the shares are low. */
int acorn_debug_profile_saturated(const acorn_debug_t *d);
/* The top counts, highest first, up to max (bank >= 0 limits it to that slot;
 * -1 takes all). Returns how many. */
size_t acorn_debug_profile_top(const acorn_debug_t *d, acorn_profile_entry_t *out,
                               size_t max, int bank);

/* Copies up to max of the newest entries, oldest first; returns how many. */
size_t acorn_debug_trace_get(const acorn_debug_t *d, acorn_trace_entry_t *out,
                             size_t max);

/* Run-control requests (step, finish, trace) arm the loop too. */
void acorn_debug_set_run_requests(acorn_debug_t *d, int count);

/* Returns the new id (> 0) or a negative ACORN_DEBUG_E_ code. cond may be
 * NULL or empty. */
int acorn_debug_bp_add(acorn_debug_t *d, uint16_t addr, int bank,
                       const char *cond, int temp, uint32_t ignore);
int acorn_debug_watch_add(acorn_debug_t *d, uint16_t addr, uint16_t len,
                          int kind, int rom_only, int bank, uint32_t ignore);
/* As watch_add, with a condition (NULL or empty for none) judged on each
 * access in range: a false one is not a hit. Returns ACORN_DEBUG_E_EXPR for
 * a bad condition. */
int acorn_debug_watch_add_cond(acorn_debug_t *d, uint16_t addr, uint16_t len,
                               int kind, int rom_only, int bank,
                               uint32_t ignore, const char *cond);
/* The Elkulator watch: record writes to addr..addr+len-1 in the hit ring
 * without stopping, replacing any earlier one and emptying the ring. Returns
 * the watch id or a negative error. */
int acorn_debug_watch_log(acorn_debug_t *d, uint16_t addr, uint16_t len,
                          int rom_only);
int acorn_debug_delete(acorn_debug_t *d, int id);
void acorn_debug_clear(acorn_debug_t *d);
int acorn_debug_enable(acorn_debug_t *d, int id, int on);

/* Table access for listings: the index-th used entry, or NULL. */
const acorn_breakpoint_t *acorn_debug_bp_at(const acorn_debug_t *d, int index);
const acorn_watchpoint_t *acorn_debug_watch_at(const acorn_debug_t *d,
                                               int index);

/* The cheap bitmap tests the run loop makes first. */
static inline int acorn_debug_exec_maybe(const acorn_debug_t *d, uint16_t a)
{
    return (d->exec_bits[a >> 3] >> (a & 7u)) & 1u;
}
static inline int acorn_debug_read_maybe(const acorn_debug_t *d, uint16_t a)
{
    return (d->read_bits[a >> 3] >> (a & 7u)) & 1u;
}
static inline int acorn_debug_write_maybe(const acorn_debug_t *d, uint16_t a)
{
    return (d->write_bits[a >> 3] >> (a & 7u)) & 1u;
}

/* The instruction about to run is at ctx->pc. Returns the id of the
 * breakpoint that stops the machine, or 0. Counts the hit, honours the bank,
 * condition and ignore count, and removes a temporary breakpoint. */
int acorn_debug_exec_hit(acorn_debug_t *d, const acorn_debug_ctx_t *ctx);

/* An access to addr by the instruction that started at ctx->pc. Returns the
 * id of the watch that stops the machine, or 0, and records the hit. */
int acorn_debug_watch_hit(acorn_debug_t *d, const acorn_debug_ctx_t *ctx,
                          uint16_t addr, int write, uint8_t value);

/* True when a fetch at addr may stop the machine and needs at_fetch. */
static inline int acorn_debug_fetch_maybe(const acorn_debug_t *d, uint16_t a)
{
    return d->skip_once != 0 || d->watch_pending != 0 ||
           d->pause_request != 0 || d->stepping != 0 ||
           d->until_kind != 0 ||
           acorn_debug_exec_maybe(d, a) != 0;
}

/* True when every fetch is recorded in the profile or the trace. */
static inline int acorn_debug_records(const acorn_debug_t *d)
{
    return d->trace_on != 0 || d->profile_on != 0;
}

/* Record a fetch that acorn_debug_fetch_maybe passed: ctx->pc and
 * ctx->rom_slot always, the registers too when the trace is on. at_fetch
 * does this after its stop tests. */
void acorn_debug_record_fetch(acorn_debug_t *d, const acorn_debug_ctx_t *ctx);

/* The machine is at an instruction fetch, ctx->pc the address, and
 * acorn_debug_fetch_maybe said yes. Returns 1 and fills d->stop when the
 * machine must stop before the instruction, else 0. The first fetch after a
 * resume or step is the one it stopped at: it runs, and counts as the first
 * stepped instruction. */
int acorn_debug_at_fetch(acorn_debug_t *d, const acorn_debug_ctx_t *ctx);

/* The CPU is jammed. Returns 1 once, with d->stop filled, until a reset. */
int acorn_debug_at_jam(acorn_debug_t *d, uint16_t pc);

/* Release the machine: run until something stops it, or for count
 * instructions (count 0 is a plain resume). */
void acorn_debug_resume(acorn_debug_t *d);
void acorn_debug_step(acorn_debug_t *d, uint32_t count);
/* Step over: one instruction, or a whole JSR, stopping with reason STEP when
 * control is back at the instruction after it with the stack as it was. Step
 * out: run until the frame the machine is in returns (an RTS or RTI with the
 * stack at or above where it is now) and stop after one more instruction, in
 * the caller. ctx describes the stopped instruction. A breakpoint or watch
 * hit inside ends either one with its own reason. */
void acorn_debug_step_over(acorn_debug_t *d, const acorn_debug_ctx_t *ctx);
void acorn_debug_step_out(acorn_debug_t *d, const acorn_debug_ctx_t *ctx);
/* Stop at the next instruction boundary. */
void acorn_debug_request_pause(acorn_debug_t *d);
/* A reset starts a new run: forget what was pending. */
void acorn_debug_on_reset(acorn_debug_t *d);

/* The last hits, oldest first, and how many have been recorded in total. */
int acorn_debug_watch_recent(const acorn_debug_t *d, acorn_watch_hit_t *out,
                             int cap);

/* Device event trace: a ring of timestamped events from the disc
 * controllers, the VIAs, the tape and the serial chip. Off until a client
 * asks: the hooks test one pointer and the ring is made on the first arm and
 * freed when the last source goes off. */
enum
{
    DEVTRACE_FDC = 1,
    DEVTRACE_VIA = 2,
    DEVTRACE_TAPE = 4,
    DEVTRACE_ACIA = 8,
    DEVTRACE_ALL = 15
};

/* Event codes, by source. a and b hold what the event names:
 * FDC  CMD (command, first parameter), DONE (result, status),
 *      CHANGE (drive, 1 inserted or 0 ejected)
 * VIA  WRITE (via 0 system or 1 user in the high byte, register, value);
 *      only the control registers, ACR to IER, as the others are too busy
 * TAPE MOTOR (on), BLOCK (UEF chunk id, length)
 * ACIA CONTROL (value), TX (value), RX (value) */
enum
{
    DEVTRACE_CMD = 1,
    DEVTRACE_DONE,
    DEVTRACE_CHANGE,
    DEVTRACE_WRITE,
    DEVTRACE_MOTOR,
    DEVTRACE_BLOCK,
    DEVTRACE_CONTROL,
    DEVTRACE_TX,
    DEVTRACE_RX
};

typedef struct
{
    uint64_t cycle;
    uint8_t source; /* one DEVTRACE_ bit */
    uint8_t code;
    uint16_t a, b;
} devtrace_entry_t;

typedef struct
{
    uint32_t mask;
    uint32_t cap;   /* a power of two */
    uint32_t count; /* events recorded, not capped */
    devtrace_entry_t *ring;
    uint64_t (*now)(void *ctx);
    void *ctx;
} devtrace_t;

extern devtrace_t *g_devtrace;

/* Records the event when its source is armed. */
void devtrace_add(devtrace_t *t, unsigned source, unsigned code, unsigned a,
                  unsigned b);

/* The hook: one untaken branch while nothing is armed. */
#define DEVTRACE(source, code, a, b)                                       \
    do                                                                     \
    {                                                                      \
        devtrace_t *dt_ = g_devtrace;                                      \
        if (__builtin_expect(dt_ != NULL, 0))                              \
        {                                                                  \
            devtrace_add(dt_, (source), (code), (unsigned)(a), (unsigned)(b)); \
        }                                                                  \
    } while (0)

/* Adds sources to the trace, making the ring on the first. now(ctx) gives
 * the machine's cycle count. Returns 0, or -1 when memory is short. */
int devtrace_arm(unsigned sources, uint64_t (*now)(void *ctx), void *ctx);
/* Removes sources; the ring is freed when none is left. */
void devtrace_disarm(unsigned sources);
/* The newest max events, oldest first. */
size_t devtrace_get(devtrace_entry_t *out, size_t max);
const char *devtrace_source_name(unsigned source);
const char *devtrace_code_name(unsigned code);

#endif
