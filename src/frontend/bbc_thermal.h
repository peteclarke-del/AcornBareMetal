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
} bbc_thermal_t;

typedef struct
{
    int throttled;
    int notice; /* the "CPU throttled" notice is due now */
} bbc_thermal_reading_t;

/* The clock is below the maximum. Zero where either is unknown. */
int bbc_thermal_is_throttled(unsigned mhz, unsigned max_mhz);

void bbc_thermal_init(bbc_thermal_t *t);
/* A clock of zero, or an unknown maximum, is no reading: the state is kept. */
bbc_thermal_reading_t bbc_thermal_update(bbc_thermal_t *t, unsigned mhz,
                                         unsigned max_mhz);

#ifdef __cplusplus
}
#endif

#endif
