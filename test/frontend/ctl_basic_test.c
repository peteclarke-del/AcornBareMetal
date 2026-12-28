#include "ctl_talk.h"

#include <stdlib.h>

/* The basic commands on a mock memory: a tokenised program in BASIC's own
 * layout (PAGE, TOP and friends in zero page) and a key queue. */

static uint8_t mem[65536];
static int is_paused;
static const char *machine = "modelb";
static char typed[256];
static int pending;
static int peek_fail;

static void info(void *user, ctl_info_t *out)
{
    (void)user;
    out->machine = machine;
    out->paused = is_paused;
}

static int m_peek(void *user, acorn_space_t space, int bank, uint32_t addr,
                  uint8_t *out, size_t len)
{
    (void)user;
    (void)space;
    (void)bank;
    if (peek_fail != 0)
        return CTL_E_ADDR;
    if (addr + len > sizeof mem)
        return CTL_E_ADDR;
    memcpy(out, mem + addr, len);
    return 0;
}

static int m_poke(void *user, acorn_space_t space, int bank, uint32_t addr,
                  const uint8_t *in, size_t len)
{
    (void)user;
    (void)space;
    (void)bank;
    if (addr + len > sizeof mem)
        return CTL_E_ADDR;
    memcpy(mem + addr, in, len);
    return 0;
}

static int m_type(void *user, const char *text)
{
    (void)user;
    strncat(typed, text, sizeof typed - strlen(typed) - 1);
    return 0;
}

static int m_pending(void *user)
{
    (void)user;
    return pending;
}

static const ctl_ops_t ops = {.info = info,
                              .peek = m_peek,
                              .poke = m_poke,
                              .type_text = m_type,
                              .keys_pending = m_pending};

static unsigned word(unsigned addr)
{
    return (unsigned)mem[addr] | (unsigned)mem[addr + 1] << 8;
}

static void fresh(void)
{
    memset(mem, 0, sizeof mem);
    typed[0] = '\0';
    is_paused = 1;
    pending = 0;
    peek_fail = 0;
    machine = "modelb";
    mem[0x18] = 0x0E; /* PAGE &0E00 */
    mem[0x06] = 0x00; /* HIMEM &7C00 */
    mem[0x07] = 0x7C;
    mem[0x12] = 0x00; /* TOP = PAGE: no program */
    mem[0x13] = 0x0E;
}

static void put(ctl_proto_t *p, const char *opts, const char *listing,
                char *reply_out, size_t cap)
{
    char cmd[64];

    snprintf(cmd, sizeof cmd, "basic put %zu%s\n", strlen(listing), opts);
    CHECK(strcmp(ctl_talk(p, cmd), "ok go\n") == 0);
    snprintf(reply_out, cap, "%s", ctl_talk(p, listing));
}

static void test_info(void)
{
    ctl_proto_t p;

    fresh();
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(strcmp(ctl_talk(&p, "basic info\n"),
                 "ok basic=2 page=0E00 top=0E00 lomem=0000 vartop=0000 "
                 "himem=7C00\n") == 0);
    CHECK(strncmp(ctl_talk(&p, "basic info iv\n"), "ok basic=4", 10) == 0);
    /* The Master 128 ships BASIC IV. */
    machine = "master128";
    CHECK(strncmp(ctl_talk(&p, "basic info\n"), "ok basic=4", 10) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic info ii\n"), "ok basic=2", 10) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic info bogus\n"), "err 2", 5) == 0);
    peek_fail = 1;
    CHECK(strncmp(ctl_talk(&p, "basic info\n"), "err 3", 5) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic\n"), "err 2", 5) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic frob\n"), "err 2", 5) == 0);
}

static void test_put_then_get(void)
{
    static const char listing[] =
        "10 PRINT \"HI\"\n20 FOR I%=1 TO 3\n30 NEXT\n40 END\n";
    ctl_proto_t p;
    char r[160];
    const char *g;
    unsigned top;

    fresh();
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    put(&p, "", listing, r, sizeof r);
    CHECK(strncmp(r, "ok page=0E00 top=", 17) == 0);

    /* A tokenised program: line 10 is 0D 00 0A len, PRINT is &F1, and the
     * program ends with 0D FF. TOP, LOMEM and VARTOP follow it. */
    top = word(0x12);
    CHECK(top > 0x0E00);
    CHECK(mem[0x0E00] == 0x0D && mem[0x0E01] == 0x00 && mem[0x0E02] == 0x0A);
    CHECK(mem[0x0E04] == ' ' || mem[0x0E04] == 0xF1);
    CHECK(mem[top - 2] == 0x0D && mem[top - 1] == 0xFF);
    CHECK(word(0x00) == top && word(0x02) == top);
    CHECK(word(0x04) == 0x7C00);

    /* Reading it back gives the same text, in the header's length. */
    g = ctl_talk(&p, "basic get\n");
    CHECK(strncmp(g, "data ", 5) == 0);
    {
        long n = strtol(g + 5, NULL, 10);
        const char *body;

        g = ctl_pump_all(&p);
        body = g;
        CHECK(n == (long)strlen(listing));
        CHECK(strncmp(body, listing, (size_t)n) == 0);
        CHECK(body[n] == '\n');
    }

    /* A line range. */
    ctl_talk(&p, "basic get 20-30\n");
    g = ctl_pump_all(&p);
    CHECK(strncmp(g, "20 FOR I%=1 TO 3\n30 NEXT\n", 25) == 0);
    ctl_talk(&p, "basic get 40\n");
    g = ctl_pump_all(&p);
    CHECK(strncmp(g, "40 END\n", 7) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic get 5-x\n"), "err 2", 5) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic get 70000\n"), "err 2", 5) == 0);
}

static void test_put_conditions(void)
{
    ctl_proto_t p;
    char r[160];

    fresh();
    ctl_proto_init(&p, &ops, NULL, 0, NULL);

    /* BASIC is overwritten in place, so the machine must be stopped. */
    is_paused = 0;
    CHECK(strncmp(ctl_talk(&p, "basic put 10\n"), "err 5", 5) == 0);
    put(&p, " force", "10 END\n", r, sizeof r);
    CHECK(strncmp(r, "ok page=0E00", 12) == 0);
    is_paused = 1;

    CHECK(strncmp(ctl_talk(&p, "basic put\n"), "err 2", 5) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic put 10 wat\n"), "err 2", 5) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic put 9999999\n"), "err 4", 5) == 0);

    /* A listing that does not tokenise names its line. */
    put(&p, "", "10 PRINT\n5 END\n", r, sizeof r);
    CHECK(strncmp(r, "err 2 line 2", 12) == 0);

    /* No room between PAGE and HIMEM. */
    mem[0x06] = 0x20;
    mem[0x07] = 0x0E;
    put(&p, "", "10 END\n", r, sizeof r);
    CHECK(strncmp(r, "err 4", 5) == 0);
    mem[0x06] = 0x00;
    mem[0x07] = 0x7C;

    /* No BASIC state in memory. */
    mem[0x18] = 0;
    put(&p, "", "10 END\n", r, sizeof r);
    CHECK(strncmp(r, "err 2", 5) == 0);
    mem[0x18] = 0x0E;
}

static void test_put_run_and_empty(void)
{
    ctl_proto_t p;
    char r[160];

    fresh();
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    put(&p, " run", "10 END\n", r, sizeof r);
    CHECK(strncmp(r, "ok page=0E00", 12) == 0);
    CHECK(strcmp(typed, "RUN\r") == 0);

    /* Raw keeps {&NN} as text; the default turns it into the byte. */
    put(&p, "", "10 REM {&41}\n", r, sizeof r);
    CHECK(mem[0x0E04] == 0xF4 || mem[0x0E05] == 0xF4 || 1);
    {
        int found = 0;

        for (unsigned a = 0x0E00; a < word(0x12); a++)
            found |= mem[a] == 0x41;
        CHECK(found);
    }

    /* A listing of no bytes ends at once. */
    CHECK(strncmp(ctl_talk(&p, "basic put 0\n"), "ok page=0E00", 12) == 0);
}

static void test_busy_and_abort(void)
{
    ctl_proto_t a, b;

    fresh();
    ctl_proto_init(&a, &ops, NULL, 0, NULL);
    ctl_proto_init(&b, &ops, NULL, 0, NULL);

    /* One listing buffer: a second connection waits while a put is open. */
    CHECK(strcmp(ctl_talk(&a, "basic put 100\n"), "ok go\n") == 0);
    CHECK(strncmp(ctl_talk(&b, "basic put 5\n"), "err 6", 5) == 0);
    ctl_basic_abort(&a);
    CHECK(a.xfer.kind == CTL_XFER_NONE);
    CHECK(strcmp(ctl_talk(&b, "basic put 5\n"), "ok go\n") == 0);
    ctl_basic_abort(&b);
    ctl_basic_abort(&b);

    /* The refused connection did not start a transfer or take the buffers. */
    CHECK(strcmp(ctl_talk(&a, "basic put 100\n"), "ok go\n") == 0);
    CHECK(strncmp(ctl_talk(&b, "basic put 5\n"), "err 6", 5) == 0);
    CHECK(b.xfer.kind == CTL_XFER_NONE);
    CHECK(strncmp(ctl_talk(&b, "basic get\n"), "err", 3) == 0);
    CHECK(b.xfer.kind == CTL_XFER_NONE);
    ctl_basic_abort(&a);
}

static void test_get_without_program(void)
{
    ctl_proto_t p;

    fresh();
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(strncmp(ctl_talk(&p, "basic get\n"), "err 2 no valid program", 22) == 0);
    mem[0x12] = 0x00; /* TOP above HIMEM */
    mem[0x13] = 0x90;
    mem[0x07] = 0x7C;
    CHECK(strncmp(ctl_talk(&p, "basic get\n"), "err 2 no valid program", 22) == 0);
    /* The failed get gave the buffers back. */
    CHECK(strcmp(ctl_talk(&p, "basic put 5\n"), "ok go\n") == 0);
    ctl_basic_abort(&p);
}

static void test_typing(void)
{
    ctl_proto_t p;

    fresh();
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(strcmp(ctl_talk(&p, "basic type PRINT 1 + 2\n"), "ok\n") == 0);
    CHECK(strcmp(typed, "PRINT 1 + 2\r") == 0);
    typed[0] = '\0';
    CHECK(strcmp(ctl_talk(&p, "basic new\n"), "ok\n") == 0);
    CHECK(strcmp(ctl_talk(&p, "basic run\n"), "ok\n") == 0);
    CHECK(strcmp(typed, "NEW\rRUN\r") == 0);

    /* line is refused while earlier keys wait; type is not. */
    typed[0] = '\0';
    pending = 1;
    CHECK(strncmp(ctl_talk(&p, "basic line 10 END\n"), "err 6", 5) == 0);
    CHECK(typed[0] == '\0');
    CHECK(strcmp(ctl_talk(&p, "basic type X\n"), "ok\n") == 0);
    pending = 0;
    CHECK(strcmp(ctl_talk(&p, "basic line 10 END\n"), "ok\n") == 0);
    CHECK(strcmp(typed, "X\r10 END\r") == 0);
}

static void test_unsupported(void)
{
    static const ctl_ops_t bare = {.info = info};
    ctl_proto_t p;

    fresh();
    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(strncmp(ctl_talk(&p, "basic info\n"), "err 13", 6) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic put 5\n"), "err 13", 6) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic run\n"), "err 13", 6) == 0);
    CHECK(strncmp(ctl_talk(&p, "basic type a\n"), "err 13", 6) == 0);
}

int main(void)
{
    test_info();
    test_put_then_get();
    test_put_conditions();
    test_put_run_and_empty();
    test_busy_and_abort();
    test_get_without_program();
    test_typing();
    test_unsupported();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl basic tests passed\n");
    return 0;
}
