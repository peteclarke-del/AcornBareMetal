/* Unit tests for the expansion compatibility rules. */
#include "bbc_compat.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static bbc_compat_set_t set_of(int n, const bbc_item_t *items)
{
    bbc_compat_set_t s = {0u, 0};

    for (int i = 0; i < n; i++) {
        s.items |= BBC_ITEM_BIT(items[i]);
        if (bbc_item_conn(items[i]) == BBC_CONN_CART) {
            s.carts++;
        }
    }
    return s;
}

static bbc_compat_result_t add(bbc_model_t m, bbc_item_t have, bbc_item_t a)
{
    bbc_compat_set_t s = set_of(1, &have);

    return bbc_compat_check(m, &s, a, NULL);
}

static void test_catalogue(void)
{
    for (int i = 0; i < BBC_ITEM_COUNT; i++) {
        CHECK(bbc_item_find(bbc_item_id((bbc_item_t)i)) == (bbc_item_t)i);
        CHECK(bbc_item_title((bbc_item_t)i)[0] != '\0');
    }
    CHECK(bbc_item_find("nothing") == BBC_ITEM_COUNT);
}

/* The six edge devices, each pair: 1 when they may share the machine. */
static void test_edge_pairs(void)
{
    static const bbc_item_t e[6] = {BBC_ITEM_PLUS1,     BBC_ITEM_PLUS3,
                                    BBC_ITEM_AP5,       BBC_ITEM_FIRSTBYTE,
                                    BBC_ITEM_ELKSD64,   BBC_ITEM_ELKSD128};
    static const int ok[6][6] = {
        /*          P1 P3 AP FB S64 S128 */
        /* Plus 1 */ {0, 1, 1, 1, 0, 0},
        /* Plus 3 */ {1, 0, 1, 0, 1, 0},
        /* AP5    */ {1, 1, 0, 1, 0, 0},
        /* First  */ {1, 0, 1, 0, 0, 0},
        /* SD64   */ {0, 1, 0, 0, 0, 0},
        /* SD128  */ {0, 0, 0, 0, 0, 0}};

    for (int a = 0; a < 6; a++) {
        for (int b = 0; b < 6; b++) {
            if (a == b) {
                CHECK(add(BBC_MODEL_ELECTRON, e[a], e[b]) ==
                      BBC_COMPAT_ALREADY);
                continue;
            }
            if (e[b] == BBC_ITEM_AP5 && e[a] != BBC_ITEM_PLUS1) {
                /* The AP5 needs a cartridge slot: see test_ap5_slot. */
                CHECK(add(BBC_MODEL_ELECTRON, e[a], e[b]) ==
                      BBC_COMPAT_NEEDS_SLOT);
                continue;
            }
            CHECK((add(BBC_MODEL_ELECTRON, e[a], e[b]) == BBC_COMPAT_OK) ==
                  ok[a][b]);
            CHECK(ok[a][b] == ok[b][a]);
        }
    }
}

static void test_edge_reasons(void)
{
    bbc_compat_set_t s = {BBC_ITEM_BIT(BBC_ITEM_PLUS1), 0};
    bbc_compat_why_t why;
    char text[80];

    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &s, BBC_ITEM_ELKSD64, &why) ==
          BBC_COMPAT_CLASH);
    CHECK(why.other == BBC_ITEM_PLUS1);
    bbc_compat_text(&why, BBC_ITEM_ELKSD64, text, sizeof(text));
    CHECK(strcmp(text, "uses the expansion edge: remove the Plus 1") == 0);

    s.items = BBC_ITEM_BIT(BBC_ITEM_ELKSD128);
    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &s, BBC_ITEM_PLUS1, &why) ==
          BBC_COMPAT_CLASH);
    bbc_compat_text(&why, BBC_ITEM_PLUS1, text, sizeof(text));
    CHECK(strcmp(text, "uses the expansion edge: remove the ElkSD128") ==
          0);
}

static void test_cartridges(void)
{
    static const bbc_item_t carts[] = {BBC_ITEM_ROMCART, BBC_ITEM_EMRAM32,
                                       BBC_ITEM_JRAM,    BBC_ITEM_ABR,
                                       BBC_ITEM_AQR,     BBC_ITEM_ELKSDP1};
    bbc_compat_set_t none = {0u, 0};
    bbc_compat_set_t p1 = {BBC_ITEM_BIT(BBC_ITEM_PLUS1), 0};
    bbc_compat_why_t why;
    char text[80];

    for (unsigned i = 0; i < sizeof(carts) / sizeof(carts[0]); i++) {
        CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &none, carts[i], &why) ==
              BBC_COMPAT_NEEDS);
        CHECK(why.other == BBC_ITEM_PLUS1);
        bbc_compat_text(&why, carts[i], text, sizeof(text));
        CHECK(strcmp(text, "needs the Plus 1") == 0);
        CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &p1, carts[i], NULL) ==
              BBC_COMPAT_OK);
    }
    /* The Master has no Plus 1. */
    CHECK(bbc_compat_check(BBC_MODEL_MASTER128, &none, BBC_ITEM_ABR, NULL) ==
          BBC_COMPAT_OK);
    CHECK(bbc_compat_check(BBC_MODEL_MASTER128, &none, BBC_ITEM_ELKSDP1, NULL) ==
          BBC_COMPAT_NOT_FOR_MODEL);
    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &p1, BBC_ITEM_MASTERSD, NULL) ==
          BBC_COMPAT_NOT_FOR_MODEL);
    CHECK(bbc_compat_check(BBC_MODEL_B, &none, BBC_ITEM_ROMCART, NULL) ==
          BBC_COMPAT_NOT_FOR_MODEL);
}

static void test_sockets(void)
{
    bbc_compat_set_t s = {BBC_ITEM_BIT(BBC_ITEM_PLUS1) |
                              BBC_ITEM_BIT(BBC_ITEM_ABR),
                          1};

    /* The same cartridge may fill both sockets; the ElkSD cartridge not. */
    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &s, BBC_ITEM_ABR, NULL) ==
          BBC_COMPAT_OK);
    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &s, BBC_ITEM_ELKSDP1, NULL) ==
          BBC_COMPAT_OK);
    s.carts = 2;
    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &s, BBC_ITEM_AQR, NULL) ==
          BBC_COMPAT_SOCKETS);
    s.items |= BBC_ITEM_BIT(BBC_ITEM_ELKSDP1);
    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &s, BBC_ITEM_ELKSDP1, NULL) ==
          BBC_COMPAT_ALREADY);
}

static void test_internal(void)
{
    CHECK(add(BBC_MODEL_ELECTRON, BBC_ITEM_SLOGGER, BBC_ITEM_OSTC) ==
          BBC_COMPAT_CLASH);
    CHECK(add(BBC_MODEL_ELECTRON, BBC_ITEM_OSTC, BBC_ITEM_SLOGGER) ==
          BBC_COMPAT_CLASH);
    /* An internal board does not use the edge. */
    CHECK(add(BBC_MODEL_ELECTRON, BBC_ITEM_PLUS1, BBC_ITEM_SLOGGER) ==
          BBC_COMPAT_OK);
    CHECK(add(BBC_MODEL_ELECTRON, BBC_ITEM_ELKSD128, BBC_ITEM_OSTC) ==
          BBC_COMPAT_OK);
    CHECK(add(BBC_MODEL_B, BBC_ITEM_PLUS1, BBC_ITEM_OSTC) ==
          BBC_COMPAT_NOT_FOR_MODEL);
}

/* The AP5 plugs into a cartridge slot, which only the Plus 1 provides. */
static void test_ap5_slot(void)
{
    bbc_compat_set_t none = {0u, 0};
    bbc_compat_set_t p1 = {BBC_ITEM_BIT(BBC_ITEM_PLUS1), 0};
    bbc_compat_set_t both = {BBC_ITEM_BIT(BBC_ITEM_PLUS1) |
                                 BBC_ITEM_BIT(BBC_ITEM_AP5), 0};
    bbc_compat_why_t why;
    char text[80];

    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &none, BBC_ITEM_AP5, &why) ==
          BBC_COMPAT_NEEDS_SLOT);
    bbc_compat_text(&why, BBC_ITEM_AP5, text, sizeof(text));
    CHECK(strcmp(text, "needs a cartridge slot") == 0);
    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &p1, BBC_ITEM_AP5, NULL) ==
          BBC_COMPAT_OK);
    p1.items |= BBC_ITEM_BIT(BBC_ITEM_PLUS3) | BBC_ITEM_BIT(BBC_ITEM_FIRSTBYTE);
    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &p1, BBC_ITEM_AP5, NULL) ==
          BBC_COMPAT_OK);
    CHECK(bbc_compat_check_remove(BBC_MODEL_ELECTRON, &both, BBC_ITEM_PLUS1,
                                  &why) == BBC_COMPAT_NEEDED_BY);
    CHECK(why.other == BBC_ITEM_AP5);
    CHECK(bbc_compat_check_remove(BBC_MODEL_ELECTRON, &both, BBC_ITEM_AP5,
                                  NULL) == BBC_COMPAT_OK);
    /* No other machine has an AP5. */
    CHECK(bbc_compat_check(BBC_MODEL_MASTER128, &none, BBC_ITEM_AP5, NULL) ==
          BBC_COMPAT_NOT_FOR_MODEL);
}

static void test_ap5_ports(void)
{
    static const bbc_item_t ports[] = {BBC_ITEM_TUBE, BBC_ITEM_JIM,
                                       BBC_ITEM_MUSIC5000, BBC_ITEM_BEEBSID,
                                       BBC_ITEM_HDISC};
    bbc_compat_set_t none = {0u, 0};
    bbc_compat_set_t ap5 = {BBC_ITEM_BIT(BBC_ITEM_AP5), 0};
    bbc_compat_why_t why;
    char text[80];

    for (unsigned i = 0; i < sizeof(ports) / sizeof(ports[0]); i++) {
        CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &none, ports[i], &why) ==
              BBC_COMPAT_NEEDS);
        bbc_compat_text(&why, ports[i], text, sizeof(text));
        CHECK(strcmp(text, "needs the AP5") == 0);
        CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &ap5, ports[i], NULL) ==
              BBC_COMPAT_OK);
        /* A BBC has the connectors itself. */
        CHECK(bbc_compat_check(BBC_MODEL_MASTER128, &none, ports[i], NULL) ==
              BBC_COMPAT_OK);
        CHECK(bbc_compat_check(BBC_MODEL_B, &none, ports[i], NULL) ==
              BBC_COMPAT_OK);
    }
}

static void test_user_port(void)
{
    bbc_compat_set_t none = {0u, 0};

    CHECK(bbc_compat_check(BBC_MODEL_B, &none, BBC_ITEM_AMX, NULL) ==
          BBC_COMPAT_OK);
    CHECK(bbc_compat_check(BBC_MODEL_BPLUS, &none, BBC_ITEM_AMX, NULL) ==
          BBC_COMPAT_OK);
    CHECK(bbc_compat_check(BBC_MODEL_MASTER128, &none, BBC_ITEM_AMX, NULL) ==
          BBC_COMPAT_OK);
    CHECK(bbc_compat_check(BBC_MODEL_ELECTRON, &none, BBC_ITEM_AMX, NULL) ==
          BBC_COMPAT_NOT_FOR_MODEL);
    CHECK(bbc_item_conn(BBC_ITEM_AMX) == BBC_CONN_USERPORT);
}

static void test_remove(void)
{
    bbc_compat_set_t s = {BBC_ITEM_BIT(BBC_ITEM_PLUS1) |
                              BBC_ITEM_BIT(BBC_ITEM_ABR) |
                              BBC_ITEM_BIT(BBC_ITEM_AP5),
                          1};
    bbc_compat_why_t why;
    char text[80];

    CHECK(bbc_compat_check_remove(BBC_MODEL_ELECTRON, &s, BBC_ITEM_PLUS1,
                                  &why) == BBC_COMPAT_NEEDED_BY);
    CHECK(why.other == BBC_ITEM_ABR);
    bbc_compat_text(&why, BBC_ITEM_PLUS1, text, sizeof(text));
    CHECK(strcmp(text, "remove the Retro Hardware ABR first") == 0);
    CHECK(bbc_compat_check_remove(BBC_MODEL_ELECTRON, &s, BBC_ITEM_AP5,
                                  NULL) == BBC_COMPAT_OK);
    s.items |= BBC_ITEM_BIT(BBC_ITEM_JIM);
    CHECK(bbc_compat_check_remove(BBC_MODEL_ELECTRON, &s, BBC_ITEM_AP5,
                                  &why) == BBC_COMPAT_NEEDED_BY);
    CHECK(why.other == BBC_ITEM_JIM);
    /* Nothing needs the AP5 on a Master. */
    CHECK(bbc_compat_check_remove(BBC_MODEL_MASTER128, &s, BBC_ITEM_AP5, NULL) ==
          BBC_COMPAT_OK);
}

int main(void)
{
    test_catalogue();
    test_edge_pairs();
    test_edge_reasons();
    test_cartridges();
    test_sockets();
    test_internal();
    test_ap5_slot();
    test_ap5_ports();
    test_user_port();
    test_remove();
    if (failures == 0) {
        printf("compat: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
