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
