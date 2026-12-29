#include "mouse.h"

#include <circle/input/mouse.h>

/* The handler runs from the USB completion path, the loop reads: plain
 * atomics are enough, since every field is independent. */
static CMouseDevice *s_device;
static int s_dx;
static int s_dy;
static unsigned s_buttons;

static unsigned amx_buttons(unsigned circle)
{
    return ((circle & MOUSE_BUTTON_LEFT) != 0u ? 1u : 0u) |
           ((circle & MOUSE_BUTTON_MIDDLE) != 0u ? 2u : 0u) |
           ((circle & MOUSE_BUTTON_RIGHT) != 0u ? 4u : 0u);
}

static void handler(unsigned buttons, int dx, int dy, int)
{
    __atomic_fetch_add(&s_dx, dx, __ATOMIC_RELAXED);
    __atomic_fetch_add(&s_dy, dy, __ATOMIC_RELAXED);
    __atomic_store_n(&s_buttons, amx_buttons(buttons), __ATOMIC_RELAXED);
}

/* A replug is seen by the device pointer changing. Circle may hand the new
 * device the old one's address, so the poll is short enough that no replug
 * by hand falls between two polls. */
#define ATTACH_EVERY_FIELDS 5u

void mouse_attach(CDeviceNameService *devices)
{
    static unsigned field;
    CDevice *found;

    if (++field < ATTACH_EVERY_FIELDS) {
        return;
    }
    field = 0;
    found = devices->GetDevice("mouse1", FALSE);
    if (found == (CDevice *)s_device) {
        return;
    }
    /* An unplugged mouse takes its handler with it. */
    s_device = nullptr;
    __atomic_store_n(&s_buttons, 0u, __ATOMIC_RELAXED);
    if (found != nullptr) {
        ((CMouseDevice *)found)->RegisterStatusHandler(handler);
        s_device = (CMouseDevice *)found;
    }
}

unsigned mouse_take(int *dx, int *dy)
{
    *dx = __atomic_exchange_n(&s_dx, 0, __ATOMIC_RELAXED);
    *dy = __atomic_exchange_n(&s_dy, 0, __ATOMIC_RELAXED);
    return __atomic_load_n(&s_buttons, __ATOMIC_RELAXED);
}
