#include "acorn_machine.h"
#include "bbc_machine_internal.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void test_bbc(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    char text[4096];

    CHECK(m != NULL);
    CHECK(acorn_machine_kind(m) == ACORN_BBC);
    CHECK(acorn_machine_bbc(m) != NULL);
    CHECK(acorn_machine_elk(m) == NULL);
    CHECK(acorn_machine_field_cycles(m) == 40000u);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_cycles(m, 1000);
    CHECK(acorn_machine_cycles(m) >= 1000);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_field_count(m) >= 1);
    acorn_machine_text_snapshot(m, text, sizeof text);
    CHECK(acorn_machine_keys_pending(m) == 0);
    acorn_machine_destroy(m);
    acorn_machine_destroy(NULL);
}

/* An empty image takes the tape out; a capture puts it back. */
static void test_bbc_tape(void)
{
    static const uint8_t none[1] = {0};
    acorn_machine_t *m = acorn_machine_create(ACORN_BBC);
    bbc_machine_t *bbc = acorn_machine_bbc(m);

    CHECK(acorn_machine_load_tape(m, (const uint8_t *)"1000 1\n", 7, NULL, 0) == 0);
    CHECK(bbc->tape_attached != 0);
    CHECK(acorn_machine_load_tape(m, none, 0, NULL, 0) == 0);
    CHECK(bbc->tape_attached == 0);
    acorn_machine_destroy(m);
}

static void test_electron(void)
{
    acorn_machine_t *m = acorn_machine_create(ACORN_ELECTRON);

    CHECK(m != NULL);
    CHECK(acorn_machine_kind(m) == ACORN_ELECTRON);
    CHECK(acorn_machine_bbc(m) == NULL);
    CHECK(acorn_machine_elk(m) != NULL);
    CHECK(acorn_machine_field_cycles(m) == 39936u);
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    CHECK(acorn_machine_field_count(m) == 1);
    CHECK(acorn_machine_cycles(m) >= 39936u);
    CHECK(acorn_machine_key_named(m, "return", 1) == 0);
    CHECK(acorn_machine_key_named(m, "no such key", 1) == -1);
    CHECK(acorn_machine_keys_pending(m) == 1);
    acorn_machine_destroy(m);
}

static void test_spaces(acorn_kind_t kind, bbc_model_t model, int plus)
{
    acorn_machine_t *m = acorn_machine_create(kind);
    uint8_t in[4] = {0x11, 0x22, 0x33, 0x44};
    uint8_t out[4];

    CHECK(m != NULL);
    if (kind == ACORN_BBC)
    {
        bbc_machine_set_model(acorn_machine_bbc(m), model);
    }
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    /* RAM round trip, visible through the CPU view. */
    CHECK(acorn_machine_poke(m, ACORN_SPACE_RAM, 0, 0x0400, in, 4) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_RAM, 0, 0x0400, out, 4) == 0);
    CHECK(memcmp(in, out, 4) == 0);
    memset(out, 0, sizeof out);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0x0400, out, 4) == 0);
    CHECK(memcmp(in, out, 4) == 0);
    /* CPU poke lands in RAM. */
    in[0] = 0x99;
    CHECK(acorn_machine_poke(m, ACORN_SPACE_CPU, 0, 0x0500, in, 1) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_RAM, 0, 0x0500, out, 1) == 0);
    CHECK(out[0] == 0x99);
    /* Ranges that leave the space fail and leave the buffer alone. */
    out[0] = 0x5A;
    CHECK(acorn_machine_peek(m, ACORN_SPACE_RAM, 0, 0x7FFE, out, 4) == -1);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_CPU, 0, 0xFFFE, out, 4) == -1);
    CHECK(out[0] == 0x5A);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_RAM, 7, 0, out, 1) == -1);
    /* The OS ROM reads but does not take writes. */
    CHECK(acorn_machine_peek(m, ACORN_SPACE_MOS, 0, 0, out, 4) == 0);
    CHECK(acorn_machine_poke(m, ACORN_SPACE_MOS, 0, 0, in, 1) == -1);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_MOS, 0, 0x3FFF, out, 2) == -1);
    /* An empty slot is absent; a missing space is refused. */
    CHECK(acorn_machine_peek(m, ACORN_SPACE_ROM, 16, 0, out, 1) == -1);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_ROM, -1, 0, out, 1) == -1);
    if (plus)
    {
        CHECK(acorn_machine_poke(m, ACORN_SPACE_SHADOW, 0, 0x4FFF, in, 1) == 0);
        CHECK(acorn_machine_poke(m, ACORN_SPACE_SHADOW, 0, 0x5000, in, 1) == -1);
        CHECK(acorn_machine_poke(m, ACORN_SPACE_ANDY, 0, 0, in, 4) == 0);
        CHECK(acorn_machine_peek(m, ACORN_SPACE_ANDY, 0, 0, out, 4) == 0);
        CHECK(out[0] == 0x99);
        CHECK(acorn_machine_poke(m, ACORN_SPACE_HAZEL, 0, 0x1FFF, in, 1) == 0);
        CHECK(acorn_machine_poke(m, ACORN_SPACE_HAZEL, 0, 0x2000, in, 1) == -1);
    }
    else
    {
        CHECK(acorn_machine_peek(m, ACORN_SPACE_SHADOW, 0, 0, out, 1) == -1);
        CHECK(acorn_machine_peek(m, ACORN_SPACE_ANDY, 0, 0, out, 1) == -1);
        CHECK(acorn_machine_peek(m, ACORN_SPACE_HAZEL, 0, 0, out, 1) == -1);
    }
    CHECK(acorn_machine_peek(NULL, ACORN_SPACE_RAM, 0, 0, out, 1) == -1);
    acorn_machine_destroy(m);
}

static acorn_machine_t *make_io_machine(acorn_kind_t kind, bbc_model_t model)
{
    acorn_machine_t *m = acorn_machine_create(kind);

    if (kind == ACORN_BBC)
    {
        bbc_machine_set_model(acorn_machine_bbc(m), model);
    }
    acorn_machine_reset(m, BBC_MACHINE_RESET_COLD);
    acorn_machine_run_field(m);
    acorn_machine_run_field(m);
    return m;
}

/* Reading the I/O space must not change the machine: a twin that was read
 * every which way runs on exactly as one that was not. */
static void test_io_peek(acorn_kind_t kind, bbc_model_t model)
{
    acorn_machine_t *a = make_io_machine(kind, model);
    acorn_machine_t *b = make_io_machine(kind, model);
    uint8_t io1[0x300];
    uint8_t io2[0x300];
    uint8_t va[0x10000];
    uint8_t vb[0x10000];

    CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 0, 0xFBFF, io1, 1) == -1);
    CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 0, 0xFC00, io1, 0x301) == -1);
    CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 1, 0xFC00, io1, 1) == -1);
    CHECK(acorn_machine_poke(a, ACORN_SPACE_IO, 0, 0xFE00, io1, 1) == -1);
    for (int pass = 0; pass < 3; pass++)
    {
        CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 0, 0xFC00, io1,
                                 sizeof io1) == 0);
        CHECK(acorn_machine_peek(a, ACORN_SPACE_IO, 0, 0xFC00, io2,
                                 sizeof io2) == 0);
        CHECK(memcmp(io1, io2, sizeof io1) == 0);
    }
    acorn_machine_run_field(a);
    acorn_machine_run_field(b);
    CHECK(acorn_machine_peek(a, ACORN_SPACE_CPU, 0, 0, va, sizeof va) == 0);
    CHECK(acorn_machine_peek(b, ACORN_SPACE_CPU, 0, 0, vb, sizeof vb) == 0);
    CHECK(memcmp(va, vb, sizeof va) == 0);
    CHECK(acorn_machine_pc(a) == acorn_machine_pc(b));
    CHECK(acorn_machine_cycles(a) == acorn_machine_cycles(b));
    acorn_machine_destroy(a);
    acorn_machine_destroy(b);
}

int main(void)
{
    test_bbc();
    test_bbc_tape();
    test_electron();
    test_spaces(ACORN_BBC, BBC_MODEL_B, 0);
    test_spaces(ACORN_BBC, BBC_MODEL_BPLUS, 1);
    test_spaces(ACORN_BBC, BBC_MODEL_MASTER128, 1);
    test_spaces(ACORN_ELECTRON, BBC_MODEL_B, 0);
    test_io_peek(ACORN_BBC, BBC_MODEL_B);
    test_io_peek(ACORN_BBC, BBC_MODEL_BPLUS);
    test_io_peek(ACORN_BBC, BBC_MODEL_MASTER128);
    test_io_peek(ACORN_ELECTRON, BBC_MODEL_B);
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("acorn machine tests passed\n");
    return 0;
}
