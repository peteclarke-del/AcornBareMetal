#ifndef BBC_CIRCLE_KERNEL_H
#define BBC_CIRCLE_KERNEL_H

#include <circle/actled.h>
#include <circle/koptions.h>
#include <circle/cputhrottle.h>
#include <circle/devicenameservice.h>
#include <circle/screen.h>
#include <circle/serial.h>
#include <circle/logger.h>
#include <circle/exceptionhandler.h>
#include <circle/interrupt.h>
#include <circle/timer.h>
#include <circle/usb/usbhcidevice.h>
#include <circle/sched/scheduler.h>
#include <SDCard/emmc.h>
#include <circle/types.h>

enum TShutdownMode
{
    ShutdownNone,
    ShutdownHalt,
    ShutdownReboot
};

class CKernel
{
public:
    CKernel(void);
    ~CKernel(void);

    boolean Initialize(void);
    TShutdownMode Run(void);

private:
    // Keep this member order: Circle initializes devices in order.
    CActLED m_ActLED;
    CKernelOptions m_Options;
    CDeviceNameService m_DeviceNameService;
    // Bare metal starts the ARM at 600 MHz; this raises it to the board's
    // maximum and drops it while the SoC is over its temperature limit.
    CCPUThrottle m_CPUThrottle;
    CScreenDevice m_Screen;
    CSerialDevice m_Serial;
    // Circle's own messages (network, USB, Wi-Fi). They are kept in the
    // logger's ring buffer, not sent to the serial port, so logging never
    // waits on the UART; bbc_circle_save_log puts them on the card.
    CLogger m_Logger;
    CExceptionHandler m_ExceptionHandler;
    CInterruptSystem m_Interrupt;
    CTimer m_Timer;
    CUSBHCIDevice m_USBHCI;
    // Runs the network tasks of the remote display while the live loop
    // waits for each field.
    CScheduler m_Scheduler;
    CEMMCDevice m_EMMC;
};

#endif
