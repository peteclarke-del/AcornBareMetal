/* The overclocked extra ticks against the reference path kept in test builds
 * (-DACORN_OC_REFERENCE): the same machine is run both ways and compared, state
 * for state, at every checkpoint: CPU registers, cycle and tick counts, RAM,
 * device registers, the picture and the sound. Synthetic programs cover every
 * model without a ROM; the real system ROMs, when present, run BASIC and a
 * fitted Tube. */
#include "acorn_machine.h"
#include "acorn_oc_reference.h"
#include "bbc_machine_internal.h"
#include "elk_machine.h"
#include "tube_cpu.h"
#include "tube_run.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef ACORN_OC_REFERENCE
#error "build with -DACORN_OC_REFERENCE"
#endif

extern const tube_cpu_def_t tube_def_65c02;

static int failures;
static int checks;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

enum
{
    MAX_CHECKPOINTS = 2048
};

static bbc_frame_t frame;

static uint64_t fnv(uint64_t h, const void *data, size_t n)
{
    const uint8_t *p = data;

    while (n-- > 0u)
    {
        h = (h ^ *p++) * 0x100000001B3ull;
    }
    return h;
}

static uint64_t fnv_u64(uint64_t h, uint64_t v)
{
    return fnv(h, &v, sizeof v);
}

static uint64_t digest(acorn_machine_t *m)
{
    uint64_t h = 0xCBF29CE484222325ull;
    acorn_debug_ctx_t r;
    acorn_hw_reg_t hw[ACORN_HW_MAX];
    uint8_t ram[0xFC00];
    int16_t audio[4096];
    size_t n;
    int count;

    memset(&r, 0, sizeof r);
    acorn_machine_regs(m, &r);
    h = fnv_u64(h, r.pc);
    h = fnv_u64(h, (uint64_t)r.a | (uint64_t)r.x << 8 | (uint64_t)r.y << 16 |
                       (uint64_t)r.s << 24 | (uint64_t)r.p << 32);
    h = fnv_u64(h, (uint64_t)r.rom_slot);
    h = fnv_u64(h, acorn_machine_cycles(m));
    h = fnv_u64(h, acorn_machine_cpu_ticks(m));
    h = fnv_u64(h, acorn_machine_field_count(m));
    h = fnv_u64(h, (uint64_t)acorn_machine_jammed(m));
    if (acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0, ram, sizeof ram) == 0)
    {
        h = fnv(h, ram, sizeof ram);
    }
    count = acorn_machine_hw_state(m, NULL, hw);
    for (int i = 0; i < count; i++)
    {
        h = fnv(h, hw[i].name, strlen(hw[i].name));
        h = fnv_u64(h, hw[i].value);
    }
    acorn_machine_render(m, &frame);
    h = fnv_u64(h, (uint64_t)frame.width << 16 | frame.height);
    h = fnv(h, frame.pixels, (size_t)frame.width * frame.height);
    do
    {
        n = acorn_machine_take_audio(m, audio, 4096);
        h = fnv(h, audio, n * sizeof audio[0]);
    } while (n == 4096u);
    return h;
}

typedef struct
{
    acorn_kind_t kind;
    bbc_model_t model;
    const char *name;
    uint8_t *os;          /* system ROM image */
    size_t os_size;
    uint8_t *basic;       /* BBC slot 15 image, or NULL */
    int tube;
    int board;            /* Electron turbo board */
    int board_option;
    const char *text;     /* typed after boot */
    unsigned fields;      /* fields to run, in uneven slices */
    int jam;              /* the program ends in a jam opcode */
    int acia;             /* serial receive interrupt raised and cleared by a fetch */
} setup_t;

static acorn_machine_t *build(const setup_t *s, unsigned ratio)
{
    acorn_machine_t *m = acorn_machine_create(s->kind);

    if (s->kind == ACORN_BBC)
    {
        bbc_machine_set_model(acorn_machine_bbc(m), s->model);
    }
    CHECK(acorn_machine_load_system_rom(m, s->os, s->os_size) == 0);
    if (s->basic != NULL)
    {
        CHECK(acorn_machine_set_slot_rom(m, 15, s->basic, 16384) == 0);
    }
    if (s->board != 0)
    {
        acorn_machine_set_board(m, (elk_board_t)s->board, s->board_option);
    }
    if (s->tube != 0)
    {
        tube_t *t = tube_create(&tube_def_65c02, NULL, TUBE_RUN_SAME);

        CHECK(t != NULL);
        acorn_machine_set_tube(m, t, 0);
    }
    acorn_machine_set_overclock(m, ratio);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    if (s->text != NULL)
    {
        acorn_machine_type_text(m, s->text);
    }
    return m;
}

/* Run the setup and record a digest after each slice. Slices are odd sizes so
 * a burst is cut at every place in its cycle. */
static size_t run(const setup_t *s, unsigned ratio, uint64_t *out)
{
    acorn_machine_t *m = build(s, ratio);
    const uint32_t fc = acorn_machine_field_cycles(m);
    size_t n = 0;

    for (unsigned f = 0; f < s->fields && n + 4u < MAX_CHECKPOINTS; f++)
    {
        if (s->acia != 0)
        {
            /* A received byte raises the ACIA interrupt; the fetch at the
             * handler address in &FE/&FF clears it. */
            static const uint8_t byte = 0x55;

            bbc_machine_serial_rx(acorn_machine_bbc(m), &byte, 1);
        }
        acorn_machine_run_cycles(m, 977u);
        out[n++] = digest(m);
        acorn_machine_run_cycles(m, fc / 3u + 13u);
        out[n++] = digest(m);
        acorn_machine_run_field(m);
        out[n++] = digest(m);
    }
    if (s->text == NULL && s->jam == 0)
    {
        uint8_t irqs = 0;

        /* The interrupt handler ran: the programs exercise the line. */
        acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0x74, &irqs, 1);
        CHECK(irqs != 0u);
    }
    acorn_machine_destroy(m);
    return n;
}

static void compare(const setup_t *s, unsigned ratio)
{
    static uint64_t a[MAX_CHECKPOINTS];
    static uint64_t b[MAX_CHECKPOINTS];
    size_t na;
    size_t nb;
    size_t i;

    acorn_oc_reference = 0;
    na = run(s, ratio, a);
    acorn_oc_reference = 1;
    nb = run(s, ratio, b);
    acorn_oc_reference = 0;
    checks++;
    CHECK(na == nb);
    for (i = 0; i < na && i < nb && a[i] == b[i]; i++)
    {
    }
    if (i < na)
    {
        printf("FAIL %s at %ux: state differs at checkpoint %zu of %zu\n",
               s->name, ratio, i, na);
        failures++;
    }
}

/* Synthetic system ROM ------------------------------------------------------*/

enum
{
    OS_BASE = 0xC000
};

static void emit(uint8_t *os, unsigned at, const uint8_t *code, size_t n)
{
    memcpy(os + (at - OS_BASE), code, n);
}

/* One program for every machine: a loop of indexed loads and stores, shifts,
 * a subroutine and writes into screen memory; a timer interrupt; a write to
 * the sound chip per pass; and, for the jam variant, a jam opcode at the end. */
static uint8_t *make_os(acorn_kind_t kind, int jam, int acia)
{
    uint8_t *os = malloc(16384);
    uint8_t setup_bbc[] = {
        0x78, 0xD8, 0xA2, 0xFF, 0x9A,              /* SEI CLD LDX #FF TXS */
        0xA9, 0xC0, 0x8D, 0x4E, 0xFE,              /* IER: T1 on */
        0xA9, 0x40, 0x8D, 0x4B, 0xFE,              /* ACR: T1 free run */
        0xA9, 0xFF, 0x8D, 0x43, 0xFE,              /* DDRA out */
        0x8D, 0x42, 0xFE,                          /* DDRB out */
        0xA9, 0xA0, 0x8D, 0x44, 0xFE,              /* T1 low */
        0xA9, 0x00, 0x8D, 0x45, 0xFE,              /* T1 high: start */
        0x58                                       /* CLI */
    };
    uint8_t setup_elk[] = {
        0x78, 0xD8, 0xA2, 0xFF, 0x9A,
        0xA9, 0x0C, 0x8D, 0x00, 0xFE,              /* enable display end, RTC */
        0xA9, 0x02, 0x8D, 0x07, 0xFE,              /* sound mode */
        0x58
    };
    uint8_t body[] = {
        0xA2, 0x00,                                /* LDX #0 */
        0xBD, 0x00, 0x04,                          /* l1: LDA &0400,X */
        0x45, 0x70,                                /* EOR &70 */
        0x2A,                                      /* ROL */
        0x9D, 0x00, 0x04,                          /* STA &0400,X */
        0x0A,                                      /* ASL */
        0x7D, 0x00, 0x05,                          /* ADC &0500,X */
        0x9D, 0x00, 0x30,                          /* STA &3000,X */
        0x9D, 0x00, 0x7C,                          /* STA &7C00,X */
        0xE6, 0x70,                                /* INC &70 */
        0x20, 0x40, 0xC1,                          /* JSR sub */
        0xE8,                                      /* INX */
        0xD0, 0xE5,                                /* BNE l1 */
        0xA5, 0x70                                 /* LDA &70 */
    };
    uint8_t sub[] = {
        0xA5, 0x71, 0x18, 0x69, 0x07, 0x85, 0x71, 0x4A,
        0x45, 0x70, 0x85, 0x72, 0x60
    };
    uint8_t sound_bbc[] = {
        0x8D, 0x4F, 0xFE,                          /* STA ORA (data) */
        0xA9, 0x00, 0x8D, 0x40, 0xFE,              /* latch: write low */
        0xA9, 0x08, 0x8D, 0x40, 0xFE,              /* write high */
    };
    uint8_t sound_elk[] = {
        0x8D, 0x06, 0xFE,                          /* frequency */
    };
    uint8_t irq_bbc[] = {
        0x48, 0xAD, 0x44, 0xFE, 0xE6, 0x74, 0x68, 0x40
    };
    /* Takes a different number of cycles on each interrupt, so the fetch
     * that clears the ACIA latch lands on every phase of an overclocked
     * burst. */
    uint8_t irq_bbc_acia[] = {
        0x48, 0xAD, 0x44, 0xFE, 0xE6, 0x74, 0xA5, 0x74, 0x29, 0x07, 0xA8,
        0x88, 0x10, 0xFD, 0x68, 0x40
    };
    uint8_t irq_elk[] = {
        0x48, 0xAD, 0x00, 0xFE, 0xE6, 0x74,
        0xA9, 0x38, 0x8D, 0x05, 0xFE, 0x68, 0x40
    };
    /* ACIA receive interrupts on, and &FE/&FF pointing at the subroutine. */
    uint8_t setup_acia[] = {
        0xA9, 0x40, 0x8D, 0x10, 0xFE,              /* serial ULA: RS423 */
        0xA9, 0x80, 0x8D, 0x08, 0xFE,
        0xA9, 0x40, 0x85, 0xFE, 0xA9, 0xC1, 0x85, 0xFF
    };
    const int bbc = kind == ACORN_BBC;
    unsigned at = OS_BASE;
    unsigned top;
    size_t n;

    memset(os, 0xEA, 16384);
    n = bbc ? sizeof setup_bbc : sizeof setup_elk;
    emit(os, at, bbc ? setup_bbc : setup_elk, n);
    at += (unsigned)n;
    if (acia != 0)
    {
        emit(os, at, setup_acia, sizeof setup_acia);
        at += (unsigned)sizeof setup_acia;
    }
    top = at;
    emit(os, at, body, sizeof body);
    at += (unsigned)sizeof body;
    n = bbc ? sizeof sound_bbc : sizeof sound_elk;
    emit(os, at, bbc ? sound_bbc : sound_elk, n);
    at += (unsigned)n;
    if (jam != 0)
    {
        os[at++ - OS_BASE] = 0x02;
    }
    else
    {
        os[at++ - OS_BASE] = 0x4C;
        os[at++ - OS_BASE] = (uint8_t)top;
        os[at++ - OS_BASE] = (uint8_t)(top >> 8);
    }
    emit(os, 0xC140, sub, sizeof sub);
    if (bbc && acia != 0)
    {
        emit(os, 0xC200, irq_bbc_acia, sizeof irq_bbc_acia);
    }
    else if (bbc)
    {
        emit(os, 0xC200, irq_bbc, sizeof irq_bbc);
    }
    else
    {
        emit(os, 0xC200, irq_elk, sizeof irq_elk);
    }
    os[0x3FFC] = 0x00;
    os[0x3FFD] = 0xC0;
    os[0x3FFE] = 0x00;
    os[0x3FFF] = 0xC2;
    return os;
}

/* Real system ROMs ----------------------------------------------------------*/

static uint8_t *slurp(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *data;
    long n;

    if (f == NULL)
    {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = malloc((size_t)n);
    if (data == NULL || fread(data, 1, (size_t)n, f) != (size_t)n)
    {
        free(data);
        data = NULL;
    }
    fclose(f);
    *size = data != NULL ? (size_t)n : 0u;
    return data;
}

static const unsigned ratios[] = {2, 8, 16, 64};

static void synthetic(void)
{
    static const struct
    {
        acorn_kind_t kind;
        bbc_model_t model;
        const char *name;
        int jam;
        int board;
        int option;
        int tube;
        int acia;
    } cases[] = {
        {ACORN_BBC, BBC_MODEL_B, "synthetic Model B", 0, 0, 0, 0, 0},
        {ACORN_BBC, BBC_MODEL_B, "synthetic Model B jam", 1, 0, 0, 0, 0},
        {ACORN_BBC, BBC_MODEL_B, "synthetic Model B ACIA", 0, 0, 0, 0, 1},
        {ACORN_BBC, BBC_MODEL_B, "synthetic Model B ACIA, Tube", 0, 0, 0, 1, 1},
        {ACORN_BBC, BBC_MODEL_BPLUS, "synthetic B+", 0, 0, 0, 0, 0},
        {ACORN_BBC, BBC_MODEL_BPLUS, "synthetic B+ ACIA", 0, 0, 0, 0, 1},
        {ACORN_BBC, BBC_MODEL_MASTER128, "synthetic Master", 0, 0, 0, 0, 0},
        {ACORN_BBC, BBC_MODEL_MASTER128, "synthetic Master ACIA, Tube", 0, 0, 0,
         1, 1},
        {ACORN_ELECTRON, BBC_MODEL_B, "synthetic Electron", 0, 0, 0, 0, 0},
        {ACORN_ELECTRON, BBC_MODEL_B, "synthetic Electron jam", 1, 0, 0, 0, 0},
        {ACORN_ELECTRON, BBC_MODEL_B, "synthetic Electron, Tube", 0, 0, 0, 1, 0},
        {ACORN_ELECTRON, BBC_MODEL_B, "synthetic Electron MRB turbo, Tube", 0,
         ELK_BOARD_MRB, 1, 1, 0},
        {ACORN_ELECTRON, BBC_MODEL_B, "synthetic Electron MRB turbo", 0,
         ELK_BOARD_MRB, 1, 0, 0},
        {ACORN_ELECTRON, BBC_MODEL_B, "synthetic Electron MRB shadow", 0,
         ELK_BOARD_MRB, 2, 0, 0},
        {ACORN_ELECTRON, BBC_MODEL_B, "synthetic Electron OSTC", 0,
         ELK_BOARD_OSTC, 1, 0, 0},
    };

    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++)
    {
        setup_t s;

        memset(&s, 0, sizeof s);
        s.kind = cases[c].kind;
        s.model = cases[c].model;
        s.name = cases[c].name;
        s.board = cases[c].board;
        s.jam = cases[c].jam;
        s.board_option = cases[c].option;
        s.tube = cases[c].tube;
        s.acia = cases[c].acia;
        s.os = make_os(s.kind, cases[c].jam, cases[c].acia);
        s.os_size = 16384;
        s.fields = 6;
        for (size_t r = 0; r < sizeof ratios / sizeof ratios[0]; r++)
        {
            compare(&s, ratios[r]);
        }
        free(s.os);
    }
}

static void real(const char *name, acorn_kind_t kind, bbc_model_t model,
                 const char *os_path, const char *basic_path, int tube,
                 int board, int option)
{
    static const char program[] =
        "MODE 2\r"
        "FOR I%=0 TO 60:PLOT 85,RND(1280),RND(1024):NEXT\r"
        "*FX19\r"
        "P.TIME\r";
    setup_t s;

    memset(&s, 0, sizeof s);
    s.kind = kind;
    s.model = model;
    s.name = name;
    s.tube = tube;
    s.board = board;
    s.board_option = option;
    s.os = slurp(os_path, &s.os_size);
    if (s.os == NULL)
    {
        printf("skip %s: no system ROM\n", name);
        return;
    }
    if (basic_path != NULL)
    {
        size_t n;

        s.basic = slurp(basic_path, &n);
        if (s.basic == NULL || n != 16384u)
        {
            printf("skip %s: no BASIC ROM\n", name);
            free(s.os);
            free(s.basic);
            return;
        }
    }
    s.text = program;
    for (size_t r = 0; r < sizeof ratios / sizeof ratios[0]; r++)
    {
        s.fields = ratios[r] >= 16u ? 60u : 100u;
        compare(&s, ratios[r]);
    }
    free(s.os);
    free(s.basic);
}

int main(void)
{
    const char *b = "roms/BBC B/MAME/bbcb/os12.rom";
    const char *basic = "roms/BBC B/MAME/bbcb/basic2.rom";

    synthetic();
    real("MOS 1.20 Model B", ACORN_BBC, BBC_MODEL_B, b, basic, 0, 0, 0);
    real("MOS 1.20 Model B, Tube", ACORN_BBC, BBC_MODEL_B, b, basic, 1, 0, 0);
    real("B+ MOS", ACORN_BBC, BBC_MODEL_BPLUS, "roms/BBC B+/MAME/bbcbp/bpos2.ic71",
         basic, 0, 0, 0);
    real("Master MOS 3.20", ACORN_BBC, BBC_MODEL_MASTER128,
         "roms/BBC Master/MAME/bbcm/mos320.ic24", NULL, 0, 0, 0);
    real("Electron", ACORN_ELECTRON, BBC_MODEL_B,
         "roms/Electron/MAME/electron/os_basic.ic2", NULL, 0, 0, 0);
    real("Electron, MRB turbo", ACORN_ELECTRON, BBC_MODEL_B,
         "roms/Electron/MAME/electron/os_basic.ic2", NULL, 0, ELK_BOARD_MRB, 1);
    if (failures == 0)
    {
        printf("oc_diff: %d comparisons passed\n", checks);
    }
    return failures == 0 ? 0 : 1;
}
