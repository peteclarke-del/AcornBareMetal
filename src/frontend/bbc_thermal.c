#include "bbc_thermal.h"

int bbc_thermal_is_throttled(unsigned mhz, unsigned max_mhz)
{
    return mhz != 0 && max_mhz != 0 && mhz < max_mhz;
}

void bbc_thermal_init(bbc_thermal_t *t)
{
    t->throttled = 0;
    t->announced = 0;
    t->power_seen = 0;
}

const char *bbc_thermal_flag_text(unsigned flag)
{
    switch (flag) {
    case BBC_THROTTLE_UNDERVOLT:
        return "Under-voltage: the supply is too weak";
    case BBC_THROTTLE_CAPPED:
        return "ARM clock capped by the firmware";
    case BBC_THROTTLE_HOT:
        return "Throttled by the firmware";
    case BBC_THROTTLE_SOFT:
        return "Soft temperature limit reached";
    default:
        return 0;
    }
}

unsigned bbc_thermal_power_new(bbc_thermal_t *t, unsigned flags)
{
    unsigned now = flags & BBC_THROTTLE_NOW;
    unsigned fresh = now & ~t->power_seen;

    t->power_seen = now;
    return fresh;
}

bbc_thermal_reading_t bbc_thermal_update(bbc_thermal_t *t, unsigned mhz,
                                         unsigned max_mhz)
{
    bbc_thermal_reading_t r = {t->throttled, 0};

    if (mhz == 0 || max_mhz == 0) {
        return r;
    }
    t->throttled = bbc_thermal_is_throttled(mhz, max_mhz);
    if (!t->throttled) {
        t->announced = 0;
    } else if (!t->announced) {
        t->announced = 1;
        r.notice = 1;
    }
    r.throttled = t->throttled;
    return r;
}
