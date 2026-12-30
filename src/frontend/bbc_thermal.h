#ifndef BBC_THERMAL_H
#define BBC_THERMAL_H

/* Whether the ARM is running below its top clock because the SoC is hot.
 *
 * The live loop reports the clock, the clock the board should hold and the
 * temperature every few seconds. A reading is throttled when the clock is
 * below the maximum; a notice is due once when an episode starts, and again
 * only after the clock has been back at the maximum. */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    int throttled;
    int announced;
    unsigned power_seen; /* firmware flags already announced */
} bbc_thermal_t;

/* The firmware's throttle flags, current conditions in the low bits. A raised
 * Pi clock makes these matter: the firmware drops the overclock under a weak
 * supply and caps it when hot. */
#define BBC_THROTTLE_UNDERVOLT 0x1u
#define BBC_THROTTLE_CAPPED 0x2u
#define BBC_THROTTLE_HOT 0x4u
#define BBC_THROTTLE_SOFT 0x8u
#define BBC_THROTTLE_NOW 0xfu

typedef struct
{
    int throttled;
    int notice; /* the "CPU throttled" notice is due now */
} bbc_thermal_reading_t;

/* The clock is below the maximum. Zero where either is unknown. */
int bbc_thermal_is_throttled(unsigned mhz, unsigned max_mhz);

/* The words for one flag (a single BBC_THROTTLE_* bit), or NULL. */
const char *bbc_thermal_flag_text(unsigned flag);

/* The conditions in the flags that were not there at the last call. A
 * condition that clears is announced again if it returns. */
unsigned bbc_thermal_power_new(bbc_thermal_t *t, unsigned flags);

void bbc_thermal_init(bbc_thermal_t *t);
/* A clock of zero, or an unknown maximum, is no reading: the state is kept. */
bbc_thermal_reading_t bbc_thermal_update(bbc_thermal_t *t, unsigned mhz,
                                         unsigned max_mhz);

#ifdef __cplusplus
}
#endif

#endif
