#include "bbc_fan.h"

#include <stddef.h>

/* Header pins a fan may use on the Pi 3 and Pi 4. */
static const int k_pins[] = {4, 5, 6, 12, 13, 14, 16, 17, 20, 21, 22, 23, 24, 25, 26, 27};

void bbc_fan_defaults(bbc_fan_settings_t *s)
{
    s->pin = BBC_FAN_NO_PIN;
    s->on_c = BBC_FAN_ON_DEFAULT;
    s->off_c = BBC_FAN_OFF_DEFAULT;
    s->active_high = 1;
}

const char *bbc_fan_pin_refusal(int pin, int pi5)
{
    if (pi5)
    {
        return pin == BBC_FAN_PI5_PIN ? NULL : "the Pi 5 fan header is pin 45";
    }
    if (pin == BBC_FAN_PI5_PIN)
    {
        return "pin 45 is the Pi 5 fan header";
    }
    if (pin < 0 || pin > 27)
    {
        return "not a header pin";
    }
    if (pin <= 1)
    {
        return "the HAT ID pins";
    }
    if (pin <= 3)
    {
        return "the I2C pins";
    }
    if (pin == 15)
    {
        return "the serial receive pin";
    }
    if (pin >= 7 && pin <= 11)
    {
        return "the SPI pins";
    }
    if (pin == 18 || pin == 19)
    {
        return "reserved for video output";
    }
    for (size_t i = 0; i < sizeof(k_pins) / sizeof(k_pins[0]); i++)
    {
        if (k_pins[i] == pin)
        {
            return NULL;
        }
    }
    return "not a header pin";
}

int bbc_fan_temps_ok(unsigned on_c, unsigned off_c)
{
    return off_c >= BBC_FAN_TEMP_MIN && on_c <= BBC_FAN_TEMP_MAX &&
           off_c < on_c;
}

int bbc_fan_active_high(const bbc_fan_settings_t *s)
{
    return s->pin == BBC_FAN_PI5_PIN ? 0 : s->active_high;
}

int bbc_fan_takes_serial(int pin)
{
    return pin == BBC_FAN_UART_TX_PIN;
}

int bbc_fan_menu_pins(int pi5)
{
    return pi5 ? 1 : (int)(sizeof(k_pins) / sizeof(k_pins[0]));
}

int bbc_fan_menu_pin(int index, int pi5)
{
    if (index < 0 || index >= bbc_fan_menu_pins(pi5))
    {
        return BBC_FAN_NO_PIN;
    }
    return pi5 ? BBC_FAN_PI5_PIN : k_pins[index];
}

void bbc_fan_init(bbc_fan_t *f)
{
    f->on = 1;
    f->read = 0;
}

int bbc_fan_update(bbc_fan_t *f, const bbc_fan_settings_t *s, unsigned celsius)
{
    int want = f->on;

    if (celsius == 0 || celsius >= s->on_c)
    {
        want = 1;
    }
    else if (celsius <= s->off_c || !f->read)
    {
        want = 0;
    }
    if (celsius != 0)
    {
        f->read = 1;
    }
    if (want == f->on)
    {
        return 0;
    }
    f->on = want;
    return 1;
}
