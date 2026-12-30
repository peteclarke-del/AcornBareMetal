/* Unit tests for the header pin table. */
#include "bbc_pins.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

int main(void)
{
    for (int pin = 0; pin <= 1; pin++) {
        CHECK(bbc_pins_refusal(pin, 0) != NULL);
    }
    for (int pin = 2; pin <= 3; pin++) {
        CHECK(bbc_pins_refusal(pin, 0) != NULL);
    }
    for (int pin = 7; pin <= 11; pin++) {
        CHECK(bbc_pins_refusal(pin, 0) != NULL);
    }
    CHECK(bbc_pins_refusal(15, 0) != NULL);
    CHECK(bbc_pins_refusal(4, 0) == NULL);
    CHECK(bbc_pins_refusal(14, 0) == NULL);
    CHECK(bbc_pins_refusal(27, 0) == NULL);
    CHECK(bbc_pins_refusal(28, 0) != NULL);
    CHECK(bbc_pins_refusal(-1, 0) != NULL);
    CHECK(bbc_pins_refusal(45, 0) != NULL);
    CHECK(bbc_pins_refusal(45, 1) == NULL);
    CHECK(bbc_pins_refusal(4, 1) != NULL);
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("pins ok\n");
    return 0;
}
