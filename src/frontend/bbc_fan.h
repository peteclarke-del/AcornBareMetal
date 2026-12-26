#ifndef BBC_FAN_H
#define BBC_FAN_H

/* A cooling fan switched by one GPIO pin.
 *
 * The pin comes from acorn.ini. The fan runs from power-up until a first
 * temperature reading, runs whenever a reading fails, comes on at fan_on and
 * goes off at fan_off. The two differ so the fan does not chatter. */

#ifdef __cplusplus
extern "C" {
#endif

#define BBC_FAN_NO_PIN (-1)
#define BBC_FAN_ON_DEFAULT 60u
#define BBC_FAN_OFF_DEFAULT 50u
#define BBC_FAN_TEMP_MIN 30u
#define BBC_FAN_TEMP_MAX 85u
/* The control line of the Pi 5 fan header, the only pin used there. */
#define BBC_FAN_PI5_PIN 45
/* The official Pi 4 case fan's control wire: also the UART transmit pin. */
#define BBC_FAN_UART_TX_PIN 14

typedef struct
{
    int pin; /* BBC_FAN_NO_PIN for no fan */
    unsigned on_c;
    unsigned off_c;
    int active_high;
} bbc_fan_settings_t;

typedef struct
{
    int on;
    int read; /* a reading has been taken */
} bbc_fan_t;

void bbc_fan_defaults(bbc_fan_settings_t *s);

/* Zero if the pin can drive a fan on this board, else a reason in plain
 * words. Header pins that the build, DPI video, the planned buses or the
 * Pi's own boot use are refused. */
const char *bbc_fan_pin_refusal(int pin, int pi5);

/* Zero if fan_on is above fan_off and both are plausible SoC temperatures. */
int bbc_fan_temps_ok(unsigned on_c, unsigned off_c);

/* The line the Pi 5 fan header needs: active low. Other pins follow the
 * setting. */
int bbc_fan_active_high(const bbc_fan_settings_t *s);

/* The pin carries the serial log's transmit line. */
int bbc_fan_takes_serial(int pin);

/* The pins offered by the menu, in order. Returns the count. */
int bbc_fan_menu_pin(int index, int pi5);
int bbc_fan_menu_pins(int pi5);

/* A fan that is running, before any reading. The first reading decides:
 * on at fan_on or above, else off. */
void bbc_fan_init(bbc_fan_t *f);

/* Apply a temperature reading (zero when the read failed). Returns 1 when
 * the fan changes state; f->on holds the new state. */
int bbc_fan_update(bbc_fan_t *f, const bbc_fan_settings_t *s, unsigned celsius);

#ifdef __cplusplus
}
#endif

#endif
