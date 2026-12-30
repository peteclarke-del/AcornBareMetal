#include "bbc_pins.h"

#include <stddef.h>

/* Why a header pin is not free. NULL means free. */
static const char *const k_reserved[BBC_PINS_HEADER_MAX + 1] = {
    "the HAT ID pins",         "the HAT ID pins",
    "the I2C pins",            "the I2C pins",
    NULL,                      NULL,
    NULL,                      "the SPI pins",
    "the SPI pins",            "the SPI pins",
    "the SPI pins",            "the SPI pins",
    NULL,                      NULL,
    NULL,                      "the serial receive pin",
};

const char *bbc_pins_refusal(int pin, int pi5)
{
    if (pi5)
    {
        return pin == BBC_PINS_PI5_FAN ? NULL
                                       : "the Pi 5 fan header is pin 45";
    }
    if (pin == BBC_PINS_PI5_FAN)
    {
        return "pin 45 is the Pi 5 fan header";
    }
    if (pin < 0 || pin > BBC_PINS_HEADER_MAX)
    {
        return "not a header pin";
    }
    if ((size_t)pin < sizeof(k_reserved) / sizeof(k_reserved[0]))
    {
        return k_reserved[pin];
    }
    return NULL;
}

const char *bbc_pins_case_refusal(int pin, int pi5)
{
    if (pi5)
    {
        return "the header pins are not driven on a Pi 5";
    }
    if (pin == 2 || pin == 3)
    {
        return NULL;
    }
    return bbc_pins_refusal(pin, 0);
}

void bbc_pins_plan_init(bbc_pins_plan_t *plan)
{
    for (int i = 0; i <= BBC_PINS_HEADER_MAX; i++)
    {
        plan->owner[i] = NULL;
    }
}

const char *bbc_pins_claim(bbc_pins_plan_t *plan, int pin, const char *user)
{
    if (pin < 0 || pin > BBC_PINS_HEADER_MAX)
    {
        return NULL;
    }
    if (plan->owner[pin] != NULL)
    {
        return plan->owner[pin];
    }
    plan->owner[pin] = user;
    return NULL;
}

int bbc_pins_dpi_last(int format)
{
    switch (format)
    {
    case 2:
        return 19;
    case 3:
        return 24;
    case 4:
    case 6:
        return 25;
    case 5:
        return 21;
    case 7:
        return 27;
    default:
        return -1;
    }
}

void bbc_pins_claim_dpi(bbc_pins_plan_t *plan, int format)
{
    for (int pin = 0; pin <= bbc_pins_dpi_last(format); pin++)
    {
        (void)bbc_pins_claim(plan, pin, "DPI video");
    }
}
