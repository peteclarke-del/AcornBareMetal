#include "tube_ula.h"

#include <stdio.h>

static int failures;

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static void set(tube_ula_t *u, uint8_t bits) { tube_ula_host_write(u, 0, 0x80 | bits); }
static void clr(tube_ula_t *u, uint8_t bits) { tube_ula_host_write(u, 0, bits); }

static void test_control(void)
{
    tube_ula_t u;
    tube_ula_init(&u);
    /* The host's presence probe: set bits, read them back, clear them. */
    set(&u, 0x3f);
    CHECK((tube_ula_host_read(&u, 0, 1) & 0x3f) == 0x3f);
    CHECK((tube_ula_para_read(&u, 0) & 0x3f) == 0x3f);
    clr(&u, 0x01);
    CHECK((tube_ula_host_read(&u, 0, 1) & 0x3f) == 0x3e);
    clr(&u, 0x3f);
    CHECK((tube_ula_host_read(&u, 0, 1) & 0x3f) == 0);
    /* Reset keeps the control bits and empties the registers. */
    set(&u, TUBE_CTRL_Q);
    tube_ula_para_write(&u, 3, 1);
    tube_ula_host_write(&u, 0, 0xc0);
    CHECK((tube_ula_host_read(&u, 0, 1) & 0x3f) == TUBE_CTRL_Q);
    CHECK(!(tube_ula_host_read(&u, 2, 1) & 0x80));
}

static void test_r1(void)
{
    tube_ula_t u;
    tube_ula_init(&u);
    CHECK((tube_ula_host_read(&u, 0, 0) & 0xc0) == 0x40);
    CHECK((tube_ula_para_read(&u, 0) & 0xc0) == 0x40);
    for (int i = 0; i < TUBE_R1_FIFO; i++)
        tube_ula_para_write(&u, 1, (uint8_t)(i + 1));
    CHECK((tube_ula_host_read(&u, 0, 0) & 0x80));
    CHECK(!(tube_ula_para_read(&u, 0) & 0x40));      /* full */
    tube_ula_para_write(&u, 1, 99);                  /* dropped */
    for (int i = 0; i < TUBE_R1_FIFO; i++)
        CHECK(tube_ula_host_read(&u, 1, 1) == i + 1);
    CHECK(!(tube_ula_host_read(&u, 0, 0) & 0x80));
    CHECK(tube_ula_para_read(&u, 0) & 0x40);
    CHECK(tube_ula_host_read(&u, 1, 1) == 99);      /* empty: last written */
    /* Host to parasite is one byte. */
    tube_ula_host_write(&u, 1, 0x55);
    CHECK(!(tube_ula_host_read(&u, 0, 0) & 0x40));
    CHECK(tube_ula_para_read(&u, 0) & 0x80);
    CHECK(tube_ula_para_read(&u, 1) == 0x55);
    CHECK(!(tube_ula_para_read(&u, 0) & 0x80));
    CHECK(tube_ula_host_read(&u, 0, 0) & 0x40);
}

static void test_r2_r4_irq(void)
{
    tube_ula_t u;
    tube_ula_init(&u);
    tube_ula_para_write(&u, 3, 0x12);
    CHECK(tube_ula_host_read(&u, 2, 0) & 0x80);
    CHECK(!(tube_ula_para_read(&u, 2) & 0x40));
    CHECK(tube_ula_host_read(&u, 3, 0) == 0x12);     /* peek keeps it */
    CHECK(tube_ula_host_read(&u, 2, 0) & 0x80);
    CHECK(tube_ula_host_read(&u, 3, 1) == 0x12);
    CHECK(!(tube_ula_host_read(&u, 2, 0) & 0x80));

    CHECK(!tube_ula_host_irq(&u));
    tube_ula_para_write(&u, 7, 4);
    CHECK(!tube_ula_host_irq(&u));                   /* Q clear */
    set(&u, TUBE_CTRL_Q);
    CHECK(tube_ula_host_irq(&u));
    CHECK(tube_ula_host_read(&u, 7, 1) == 4);
    CHECK(!tube_ula_host_irq(&u));

    CHECK(!tube_ula_para_irq(&u));
    set(&u, TUBE_CTRL_I | TUBE_CTRL_J);
    tube_ula_host_write(&u, 1, 7);
    CHECK(tube_ula_para_irq(&u));
    tube_ula_para_read(&u, 1);
    CHECK(!tube_ula_para_irq(&u));
    tube_ula_host_write(&u, 7, 8);
    CHECK(tube_ula_para_irq(&u));
    clr(&u, TUBE_CTRL_J);
    CHECK(!tube_ula_para_irq(&u));
}

static void test_r3(void)
{
    tube_ula_t u;
    tube_ula_init(&u);
    /* After reset the stale byte keeps NMI quiet when M is set. */
    set(&u, TUBE_CTRL_M);
    CHECK(!tube_ula_para_nmi(&u));
    /* Host reads it: the parasite's register is empty, NMI rises once. */
    tube_ula_host_read(&u, 5, 1);
    CHECK(tube_ula_para_nmi(&u));
    CHECK(!tube_ula_para_nmi(&u));
    /* One-byte transfer host to parasite. */
    tube_ula_host_write(&u, 5, 0xa1);
    CHECK(tube_ula_para_read(&u, 4) & 0x80);
    CHECK(tube_ula_para_read(&u, 5) == 0xa1);
    /* Two-byte mode needs both bytes before the parasite sees data. */
    set(&u, TUBE_CTRL_V);
    tube_ula_host_write(&u, 5, 1);
    CHECK(tube_ula_host_read(&u, 4, 0) & 0x40);
    tube_ula_host_write(&u, 5, 2);
    CHECK(!(tube_ula_host_read(&u, 4, 0) & 0x40));
    CHECK(tube_ula_para_read(&u, 5) == 1);
    CHECK(!(tube_ula_host_read(&u, 4, 0) & 0x40));   /* still part way */
    CHECK(tube_ula_para_read(&u, 5) == 2);
    CHECK(tube_ula_host_read(&u, 4, 0) & 0x40);
    /* Parasite to host in two-byte mode. */
    tube_ula_host_read(&u, 5, 1);
    tube_ula_para_write(&u, 5, 9);
    CHECK(!(tube_ula_host_read(&u, 4, 0) & 0x80));
    tube_ula_para_write(&u, 5, 10);
    CHECK(tube_ula_host_read(&u, 4, 0) & 0x80);
    CHECK(tube_ula_host_read(&u, 5, 1) == 9);
    CHECK(tube_ula_host_read(&u, 4, 0) & 0x80);
    CHECK(tube_ula_host_read(&u, 5, 1) == 10);
}

static void test_reset_and_select(void)
{
    tube_ula_t u;
    tube_ula_init(&u);
    CHECK(!tube_ula_para_reset(&u));
    unsigned g = tube_ula_para_reset_gen(&u);
    set(&u, TUBE_CTRL_P);
    CHECK(tube_ula_para_reset(&u));
    CHECK(tube_ula_para_reset_gen(&u) == g + 1);
    set(&u, TUBE_CTRL_P);
    CHECK(tube_ula_para_reset_gen(&u) == g + 1);     /* no new edge */
    clr(&u, TUBE_CTRL_P);
    CHECK(!tube_ula_para_reset(&u));
    tube_ula_host_write(&u, 6, 3);
    CHECK(tube_ula_host_selected(&u) == 3);
}

/* A worker that keeps the levels until line_gen moves sees what asking every
 * time would, after any mix of host and parasite accesses. */
static void test_line_gen(void)
{
    tube_ula_t u;
    unsigned seed = 12345, cached_gen;
    int irq, nmi;

    tube_ula_init(&u);
    cached_gen = tube_ula_line_gen(&u);
    irq = tube_ula_para_irq(&u);
    nmi = tube_ula_para_nmi_level(&u);
    for (unsigned i = 0; i < 200000; i++) {
        unsigned g;

        seed = seed * 1664525u + 1013904223u;
        unsigned reg = (seed >> 8) & 7u;
        uint8_t v = (uint8_t)(seed >> 16);

        switch ((seed >> 4) & 7u) {
        case 0: case 1: tube_ula_host_write(&u, reg, reg == 0 ? (uint8_t)(v & 0xbf) : v); break;
        case 2: (void)tube_ula_host_read(&u, reg, 1); break;
        case 3: (void)tube_ula_host_read(&u, reg, 0); break;
        case 4: case 5: (void)tube_ula_para_read(&u, reg); break;
        case 6: tube_ula_para_write(&u, reg, v); break;
        default: if ((seed >> 24) < 4) tube_ula_reset(&u); break;
        }
        g = tube_ula_line_gen(&u);
        if (g != cached_gen) {
            irq = tube_ula_para_irq(&u);
            nmi = tube_ula_para_nmi_level(&u);
            cached_gen = g;
        }
        if (irq != tube_ula_para_irq(&u) || nmi != tube_ula_para_nmi_level(&u)) {
            CHECK(irq == tube_ula_para_irq(&u));
            CHECK(nmi == tube_ula_para_nmi_level(&u));
            return;
        }
    }
}

int main(void)
{
    test_line_gen();
    test_control();
    test_r1();
    test_r2_r4_irq();
    test_r3();
    test_reset_and_select();
    if (failures) {
        fprintf(stderr, "%d failures\n", failures);
        return 1;
    }
    puts("tube_ula: ok");
    return 0;
}
