/* Unit tests for the DES used by VNC authentication. */
#include "vnc_des.h"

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

static void test_des(void)
{
    static const uint8_t key[8] = { 0x13, 0x34, 0x57, 0x79, 0x9B, 0xBC, 0xDF,
                                    0xF1 };
    static const uint8_t in[8] = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD,
                                   0xEF };
    static const uint8_t want[8] = { 0x85, 0xE8, 0x13, 0x54, 0x0F, 0x0A, 0xB4,
                                     0x05 };
    /* Computed by tools/qa/rfb_client.py for password "secret" and the
     * challenge 00 01 .. 0F. */
    static const uint8_t auth[16] = {
        0xee, 0x22, 0x53, 0x9f, 0x33, 0xa5, 0x98, 0x3e,
        0xc1, 0x2f, 0x9c, 0x2e, 0xdb, 0xc9, 0x95, 0xdd
    };
    uint8_t out[8], other[16], challenge[16], response[16];
    unsigned i;

    vnc_des_encrypt(key, in, out);
    CHECK(memcmp(out, want, 8) == 0);
    for (i = 0; i < 16; i++) {
        challenge[i] = (uint8_t)i;
    }
    vnc_auth_response("secret", challenge, response);
    CHECK(memcmp(response, auth, 16) == 0);
    vnc_auth_response("secret99", challenge, other);
    vnc_auth_response("secret99x", challenge, response);
    CHECK(memcmp(other, response, 16) == 0);
}

int main(void)
{
    test_des();
    if (failures != 0) {
        printf("des: %d failures\n", failures);
        return 1;
    }
    printf("des: all tests passed\n");
    return 0;
}
