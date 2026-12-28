/* Unit tests for the BREAK hold and Alt+M chord. */
#include "bbc_keychord.h"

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

static bbc_break_event_t run(bbc_keychord_t *s, unsigned fields)
{
    bbc_break_event_t last = BBC_BREAK_NONE;

    while (fields-- > 0u) {
        bbc_break_event_t e = bbc_break_tick(s);

        if (e != BBC_BREAK_NONE) {
            last = e;
        }
    }
    return last;
}

static void test_short_press(void)
{
    bbc_keychord_t s;

    memset(&s, 0, sizeof(s));
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 1) == BBC_BREAK_NONE);
    CHECK(bbc_break_holding(&s));
    CHECK(run(&s, BBC_BREAK_HOLD_FIELDS - 1u) == BBC_BREAK_NONE);
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_RESET);
    CHECK(!bbc_break_holding(&s));
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_NONE);
}

static void test_long_hold(void)
{
    bbc_keychord_t s;

    memset(&s, 0, sizeof(s));
    bbc_break_set(&s, BBC_BREAK_SRC_USB, 1);
    CHECK(run(&s, BBC_BREAK_HOLD_FIELDS) == BBC_BREAK_MENU);
    CHECK(!bbc_break_holding(&s));
    CHECK(run(&s, 500u) == BBC_BREAK_NONE);
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_NONE);
    /* The next press starts afresh. */
    bbc_break_set(&s, BBC_BREAK_SRC_USB, 1);
    CHECK(bbc_break_holding(&s));
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_RESET);
}

static void test_sources(void)
{
    bbc_keychord_t s;

    memset(&s, 0, sizeof(s));
    bbc_break_set(&s, BBC_BREAK_SRC_USB, 1);
    run(&s, 60u);
    bbc_break_set(&s, BBC_BREAK_SRC_REMOTE, 1);
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_NONE);
    CHECK(run(&s, 40u) == BBC_BREAK_MENU); /* the hold carried on */
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_REMOTE, 0) == BBC_BREAK_NONE);
}

static void test_clear_while_held(void)
{
    bbc_keychord_t s;

    memset(&s, 0, sizeof(s));
    bbc_break_set(&s, BBC_BREAK_SRC_USB, 1);
    run(&s, 30u);
    bbc_break_clear(&s); /* the menu opened by another route */
    CHECK(!bbc_break_holding(&s));
    CHECK(run(&s, 300u) == BBC_BREAK_NONE);
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_NONE);
    /* Clear with nothing held leaves the next press alone. */
    bbc_break_clear(&s);
    bbc_break_set(&s, BBC_BREAK_SRC_USB, 1);
    CHECK(bbc_break_holding(&s));
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_RESET);
}

static void test_close_by_hold(void)
{
    bbc_keychord_t s;

    memset(&s, 0, sizeof(s));
    bbc_break_set(&s, BBC_BREAK_SRC_USB, 1);
    CHECK(run(&s, BBC_BREAK_HOLD_FIELDS) == BBC_BREAK_MENU);
    bbc_break_clear(&s); /* the menu opened */
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_NONE);
    bbc_break_set(&s, BBC_BREAK_SRC_USB, 1);
    CHECK(run(&s, BBC_BREAK_HOLD_FIELDS) == BBC_BREAK_MENU);
    bbc_break_clear(&s); /* the menu closed */
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_NONE);
}

static void test_drop(void)
{
    bbc_keychord_t s;

    memset(&s, 0, sizeof(s));
    bbc_break_set(&s, BBC_BREAK_SRC_REMOTE, 1);
    run(&s, BBC_BREAK_HOLD_FIELDS);
    bbc_break_drop(&s, BBC_BREAK_SRC_REMOTE);
    bbc_break_set(&s, BBC_BREAK_SRC_USB, 1);
    CHECK(bbc_break_set(&s, BBC_BREAK_SRC_USB, 0) == BBC_BREAK_RESET);
    bbc_break_set(&s, BBC_BREAK_SRC_REMOTE, 1);
    bbc_break_drop(&s, BBC_BREAK_SRC_REMOTE);
    CHECK(!bbc_break_holding(&s));
}

static void test_remote_alt_m(void)
{
    bbc_keychord_t s;

    memset(&s, 0, sizeof(s));
    CHECK(bbc_chord_remote(&s, 'm', 1) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'm', 0) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 0xFFE9u, 1) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'm', 1) == BBC_CHORD_TOGGLE);
    CHECK(bbc_chord_remote(&s, 'm', 1) == BBC_CHORD_SWALLOW);
    CHECK(bbc_chord_remote(&s, 0xFFE9u, 0) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'm', 0) == BBC_CHORD_SWALLOW);
    CHECK(bbc_chord_remote(&s, 'm', 1) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'm', 0) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 0xFFEAu, 1) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'M', 1) == BBC_CHORD_TOGGLE);
    bbc_chord_remote_reset(&s);
    CHECK(bbc_chord_remote(&s, 'M', 0) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'm', 1) == BBC_CHORD_PASS);
}

static void test_alt_m(void)
{
    bbc_keychord_t s;
    uint8_t out[6];
    const uint8_t none[6] = {0};
    const uint8_t m[6] = {0x10, 0, 0, 0, 0, 0};
    const uint8_t am[6] = {0x04, 0x10, 0, 0, 0, 0};

    memset(&s, 0, sizeof(s));
    CHECK(bbc_chord_alt_m(&s, 0x04, none, out) == 0);
    CHECK(bbc_chord_alt_m(&s, 0x04, m, out) == 1);
    CHECK(out[0] == 0);
    CHECK(bbc_chord_alt_m(&s, 0x04, m, out) == 0); /* still held */
    CHECK(out[0] == 0);
    CHECK(bbc_chord_alt_m(&s, 0x00, m, out) == 0); /* Alt up, M held */
    CHECK(out[0] == 0);
    CHECK(bbc_chord_alt_m(&s, 0x00, none, out) == 0);
    /* Plain M and right Alt. */
    CHECK(bbc_chord_alt_m(&s, 0x00, m, out) == 0);
    CHECK(out[0] == 0x10);
    CHECK(bbc_chord_alt_m(&s, 0x00, none, out) == 0);
    CHECK(bbc_chord_alt_m(&s, 0x40, m, out) == 1);
    CHECK(bbc_chord_alt_m(&s, 0x40, none, out) == 0);
    /* Other keys pass on beside the hidden M. */
    CHECK(bbc_chord_alt_m(&s, 0x04, am, out) == 1);
    CHECK(out[0] == 0x04 && out[1] == 0);
    /* M held before Alt is not the chord. */
    bbc_chord_alt_m(&s, 0, none, out);
    CHECK(bbc_chord_alt_m(&s, 0, m, out) == 0);
    CHECK(bbc_chord_alt_m(&s, 0x04, m, out) == 0);
    CHECK(out[0] == 0x10);
}

static void test_alt_k(void)
{
    bbc_keychord_t s;
    uint8_t out[6];
    const uint8_t none[6] = {0};
    const uint8_t k[6] = {0x0E, 0, 0, 0, 0, 0};
    const uint8_t mk[6] = {0x10, 0x0E, 0, 0, 0, 0};

    memset(&s, 0, sizeof(s));
    CHECK(bbc_chord_alt_k(&s, 0x04, k, out) == 1);
    CHECK(out[0] == 0);
    CHECK(bbc_chord_alt_k(&s, 0x04, k, out) == 0);
    CHECK(bbc_chord_alt_k(&s, 0x00, none, out) == 0);
    CHECK(bbc_chord_alt_k(&s, 0x00, k, out) == 0);
    CHECK(out[0] == 0x0E);
    /* K does not disturb M's state, and M keeps passing. */
    bbc_chord_alt_k(&s, 0, none, out);
    CHECK(bbc_chord_alt_k(&s, 0x04, mk, out) == 1);
    CHECK(out[0] == 0x10 && out[1] == 0);
    CHECK(bbc_chord_alt_m(&s, 0x04, out, out) == 1);
}

static void test_remote_alt_k(void)
{
    bbc_keychord_t s;

    memset(&s, 0, sizeof(s));
    CHECK(bbc_chord_remote(&s, 'k', 1) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'k', 0) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 0xFFE9u, 1) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'K', 1) == BBC_CHORD_KEYBOARD);
    CHECK(bbc_chord_remote(&s, 'k', 1) == BBC_CHORD_SWALLOW);
    CHECK(bbc_chord_remote(&s, 'k', 0) == BBC_CHORD_SWALLOW);
    CHECK(bbc_chord_remote(&s, 'k', 0) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'm', 1) == BBC_CHORD_TOGGLE);
}

static void test_remote_alt_v(void)
{
    bbc_keychord_t s;

    memset(&s, 0, sizeof(s));
    /* V alone is a key for the machine. */
    CHECK(bbc_chord_remote(&s, 'v', 1) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'v', 0) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 0xFFEAu, 1) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'v', 1) == BBC_CHORD_PASTE);
    /* Its repeat and release never reach the machine or paste again. */
    CHECK(bbc_chord_remote(&s, 'V', 1) == BBC_CHORD_SWALLOW);
    CHECK(bbc_chord_remote(&s, 0xFFEAu, 0) == BBC_CHORD_PASS);
    CHECK(bbc_chord_remote(&s, 'v', 0) == BBC_CHORD_SWALLOW);
    CHECK(bbc_chord_remote(&s, 'v', 1) == BBC_CHORD_PASS);
}

int main(void)
{
    test_remote_alt_v();
    test_short_press();
    test_long_hold();
    test_sources();
    test_clear_while_held();
    test_close_by_hold();
    test_drop();
    test_alt_m();
    test_remote_alt_m();
    test_alt_k();
    test_remote_alt_k();
    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("keychord: all tests passed\n");
    return 0;
}
