#ifndef BBC_CIRCLE_LIVE_H
#define BBC_CIRCLE_LIVE_H

#include <circle/devicenameservice.h>
#include <circle/interrupt.h>
#include <circle/screen.h>
#include <circle/serial.h>
#include <circle/usb/usbhcidevice.h>

struct bbc_live_devices {
    CScreenDevice *screen;
    CSerialDevice *serial;
    CDeviceNameService *devices;
    CUSBHCIDevice *usb; /* null when the controller did not start */
    CInterruptSystem *interrupt;
};

/* Run the emulated machine in real time from the ROMs on the SD card,
 * drawing to the screen, playing its sound over HDMI and reading the USB
 * keyboard. Returns only when
 * the card has no MOS ROM. */
void bbc_live_run(const bbc_live_devices &devices);

/* The control port asks which card path the machine holds (text saying why,
 * or null) and has a disc or the MMB saved before the file is read. */
const char *bbc_live_holds(const char *path);
void bbc_live_flush(const char *path);

/* Fast forward: how many emulated fields run for each one shown (a
 * bbc_fastfwd_t value). Sound is muted while it is on. */
void bbc_live_set_fastfwd(int mode);
int bbc_live_fastfwd(void);

#endif
