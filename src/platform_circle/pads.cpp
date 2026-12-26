#include "pads.h"

#include <circle/synchronize.h>
#include <circle/usb/usbgamepad.h>

#include <string.h>

/* One slot per Circle pad number: upad1 is slot 0. The handler runs from the
 * USB completion path and is the only writer; seq is odd while it writes. */
struct pad_slot {
    CUSBGamePadDevice *device;
    /* The driver normalises buttons and d-pad to GamePadButton* bits. */
    volatile unsigned known;
    volatile unsigned seq;
    bbc_pad_t state;
};

static pad_slot s_slots[PADS_MAX];

/* An axis spread over the whole of -32768..32767. */
static int16_t axis(const TGamePadState *s, unsigned which)
{
    if ((int)which >= s->naxes) {
        return 0;
    }
    int min = s->axes[which].minimum;
    int max = s->axes[which].maximum;
    int v = s->axes[which].value;

    if (max <= min) {
        return 0;
    }
    long long n = ((long long)(v - min) * 65535) / (max - min) - 32768;

    return (int16_t)(n < -32768 ? -32768 : n > 32767 ? 32767 : n);
}

static uint32_t button(unsigned buttons, unsigned mask, int bit)
{
    return (buttons & mask) != 0u ? 1u << bit : 0u;
}

static void handler(unsigned index, const TGamePadState *s)
{
    if (index >= PADS_MAX) {
        return;
    }
    bbc_pad_t pad;
    unsigned b = s->buttons;

    memset(&pad, 0, sizeof(pad));
    pad.present = 1;
    pad.lx = axis(s, GamePadAxisLeftX);
    pad.ly = axis(s, GamePadAxisLeftY);
    pad.rx = axis(s, GamePadAxisRightX);
    pad.ry = axis(s, GamePadAxisRightY);
    if (s_slots[index].known != 0u) {
        pad.buttons = button(b, GamePadButtonA, BBC_PAD_A) |
                      button(b, GamePadButtonB, BBC_PAD_B) |
                      button(b, GamePadButtonX, BBC_PAD_X) |
                      button(b, GamePadButtonY, BBC_PAD_Y) |
                      button(b, GamePadButtonLB, BBC_PAD_LB) |
                      button(b, GamePadButtonRB, BBC_PAD_RB) |
                      button(b, GamePadButtonLT, BBC_PAD_LT) |
                      button(b, GamePadButtonRT, BBC_PAD_RT) |
                      button(b, GamePadButtonSelect | GamePadButtonMinus,
                             BBC_PAD_BACK) |
                      button(b, GamePadButtonStart | GamePadButtonPlus,
                             BBC_PAD_START) |
                      button(b, GamePadButtonL3, BBC_PAD_L3) |
                      button(b, GamePadButtonR3, BBC_PAD_R3);
        pad.hat = (uint8_t)((((b & GamePadButtonUp) != 0u) ? BBC_PAD_HAT_UP : 0u) |
                            (((b & GamePadButtonDown) != 0u) ? BBC_PAD_HAT_DOWN : 0u) |
                            (((b & GamePadButtonLeft) != 0u) ? BBC_PAD_HAT_LEFT : 0u) |
                            (((b & GamePadButtonRight) != 0u) ? BBC_PAD_HAT_RIGHT : 0u));
    } else {
        /* A generic HID pad: raw button bits and a hat switch. */
        bbc_pad_from_hid(&pad, b, s->hats, s->nhats);
    }

    pad_slot *slot = &s_slots[index];

    slot->seq++;
    DataMemBarrier();
    slot->state = pad;
    DataMemBarrier();
    slot->seq++;
}

/* Plugging a pad in takes far longer than the poll interval, so a device
 * pointer seen twice is the same device. */
#define ATTACH_EVERY_FIELDS 25u

void pads_attach(CDeviceNameService *devices)
{
    static unsigned field;

    if (++field < ATTACH_EVERY_FIELDS) {
        return;
    }
    field = 0;
    for (unsigned i = 0; i < PADS_MAX; i++) {
        CDevice *found = devices->GetDevice("upad", i + 1u, FALSE);
        pad_slot *slot = &s_slots[i];

        if (found == (CDevice *)slot->device) {
            continue;
        }
        /* An unplugged pad's handler is gone with it, so from here until a new
         * handler is registered nothing writes the slot: this is the only
         * writer then, and pads_poll skips a slot with no device. */
        slot->device = nullptr;
        if (found == nullptr) {
            continue;
        }
        memset(&slot->state, 0, sizeof(slot->state));
        slot->seq = 0;
        slot->known = (((CUSBGamePadDevice *)found)->GetProperties() &
                       GamePadPropertyIsKnown) != 0u;
        DataMemBarrier();
        ((CUSBGamePadDevice *)found)->RegisterStatusHandler(handler);
        slot->device = (CUSBGamePadDevice *)found;
    }
}

unsigned pads_count(void)
{
    unsigned n = 0;

    for (unsigned i = 0; i < PADS_MAX; i++) {
        n += s_slots[i].device != nullptr;
    }
    return n;
}

int pads_poll(unsigned nth, bbc_pad_t *out)
{
    for (unsigned i = 0; i < PADS_MAX; i++) {
        pad_slot *slot = &s_slots[i];
        unsigned seq;

        if (slot->device == nullptr || nth-- != 0u) {
            continue;
        }
        /* The handler writes in a few instructions; a pad that is mid-write
         * on every try reads as absent for this field. */
        for (unsigned tries = 0; tries < 8u; tries++) {
            seq = slot->seq;
            DataMemBarrier();
            *out = slot->state;
            DataMemBarrier();
            if ((seq & 1u) == 0u && seq == slot->seq) {
                return out->present;
            }
        }
        return 0;
    }
    return 0;
}
