#include "circle_hal.h"

#include "format.h"

#include <circle/cputhrottle.h>
#include <circle/machineinfo.h>
#include <circle/sysconfig.h>

#include <string.h>

/* The model of the board the image is running on, as the firmware reports
 * it, and what Circle drives it with. One image is built for each of the Pi
 * 3 family (RASPPI 3), the Pi 4 and the Pi 5 (RASPPI 5), so the board can
 * only differ from the build when a card carries the wrong kernel. */

static const char *build_soc(void)
{
#if RASPPI <= 3
    return "BCM2837";
#elif RASPPI == 4
    return "BCM2711";
#else
    return "BCM2712";
#endif
}

static const char *network_name(TMachineModel model)
{
#if RASPPI >= 5
    (void)model;
    return "MACB (on board)";
#elif RASPPI == 4
    (void)model;
    return "BCM54213 GENET (on board)";
#else
    switch (model) {
    case MachineModel3BPlus:
        return "LAN7800 (USB)";
    case MachineModel3B:
    case MachineModel2B:
        return "SMSC951x (USB)";
    default:
        return "none";
    }
#endif
}

extern "C" void bbc_circle_board(bbc_circle_board_t *board)
{
    CMachineInfo *info = CMachineInfo::Get();
    CCPUThrottle *throttle = CCPUThrottle::Get();
    unsigned max_clock = throttle != nullptr ? throttle->GetMaxClockRate() : 0u;
    unsigned min_clock = throttle != nullptr ? throttle->GetMinClockRate() : 0u;

    memset(board, 0, sizeof(*board));
    bbc_snprintf(board->name, sizeof(board->name), "%s",
                 info != nullptr ? info->GetMachineName() : "Unknown");
    bbc_snprintf(board->soc, sizeof(board->soc), "%s",
                 info != nullptr ? info->GetSoCName() : "Unknown");
    board->revision = info != nullptr ? info->GetRevisionRaw() : 0u;
    board->ram_mb = info != nullptr ? info->GetRAMSize() : 0u;
    /* Circle keeps 600 (MHz) until the firmware has answered, and Hz after. */
    board->arm_max_mhz = max_clock >= 100000u ? max_clock / 1000000u : max_clock;
    board->arm_min_mhz = min_clock >= 100000u ? min_clock / 1000000u : min_clock;
    board->build = RASPPI <= 3 ? 3u : (unsigned)RASPPI;
    board->matches_build = info != nullptr &&
                           strcmp(board->soc, build_soc()) == 0;
    board->network = network_name(info != nullptr ? info->GetMachineModel()
                                                  : MachineModelUnknown);
    board->usb = RASPPI <= 3 ? "DWC2" : "xHCI";
}

extern "C" void bbc_circle_board_summary(char *out, size_t cap)
{
    bbc_circle_board_t board;

    bbc_circle_board(&board);
    (void)bbc_snprintf(out, cap, "%s, %s, %u MB, ARM up to %u MHz", board.name,
                       board.soc, board.ram_mb, board.arm_max_mhz);
}

static bbc_host_family_t host_family(TMachineModel model)
{
    switch (model) {
    case MachineModelZero2W:
        return BBC_HOST_ZERO2W;
    case MachineModel3APlus:
    case MachineModel3B:
    case MachineModel3BPlus:
        return BBC_HOST_PI3;
    case MachineModel4B:
    case MachineModel400:
    case MachineModelCM4:
    case MachineModelCM4S:
        return BBC_HOST_PI4;
    case MachineModel5:
    case MachineModel500:
    case MachineModelCM5:
    case MachineModelCM5Lite:
        return BBC_HOST_PI5;
    default:
        return BBC_HOST_UNKNOWN;
    }
}

/* An unanswered clock query counts as Circle's own 600 MHz default, which
 * holds back what a faster nominal clock would grant. */
extern "C" void bbc_circle_host(bbc_host_t *host)
{
    CMachineInfo *info = CMachineInfo::Get();
    bbc_circle_board_t board;

    bbc_circle_board(&board);
    bbc_host_make(host,
                  info != nullptr ? host_family(info->GetMachineModel())
                                  : BBC_HOST_UNKNOWN,
                  board.arm_max_mhz != 0u ? board.arm_max_mhz : 600u);
}
