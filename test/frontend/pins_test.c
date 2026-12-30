/* Unit tests for the header pin table. */
#include "bbc_pins.h"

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

static void test_plan(void)
{
    bbc_pins_plan_t plan;

    bbc_pins_plan_init(&plan);
    CHECK(bbc_pins_claim(&plan, 5, "fan") == NULL);
    CHECK(strcmp(bbc_pins_claim(&plan, 5, "led"), "fan") == 0);
    CHECK(bbc_pins_claim(&plan, 6, "led") == NULL);
    CHECK(bbc_pins_claim(&plan, 45, "fan") == NULL);
    CHECK(bbc_pins_claim(&plan, 45, "led") == NULL);
    CHECK(bbc_pins_claim(&plan, -1, "led") == NULL);
    CHECK(bbc_pins_dpi_last(1) == -1 && bbc_pins_dpi_last(0) == -1);
    CHECK(bbc_pins_dpi_last(2) == 19 && bbc_pins_dpi_last(5) == 21);
    CHECK(bbc_pins_dpi_last(7) == 27);
    bbc_pins_plan_init(&plan);
    bbc_pins_claim_dpi(&plan, 5);
    CHECK(strcmp(bbc_pins_claim(&plan, 21, "led"), "DPI video") == 0);
    CHECK(bbc_pins_claim(&plan, 22, "led") == NULL);
    bbc_pins_plan_init(&plan);
    bbc_pins_claim_dpi(&plan, 0);
    CHECK(bbc_pins_claim(&plan, 0, "led") == NULL);
}

static void test_case_pins(void)
{
    CHECK(bbc_pins_case_refusal(2, 0) == NULL && bbc_pins_case_refusal(3, 0) == NULL);
    CHECK(bbc_pins_case_refusal(0, 0) != NULL && bbc_pins_case_refusal(15, 0) != NULL);
    CHECK(bbc_pins_case_refusal(14, 0) == NULL);
    CHECK(bbc_pins_case_refusal(4, 1) != NULL);
}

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
    test_plan();
    test_case_pins();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("pins ok\n");
    return 0;
}
