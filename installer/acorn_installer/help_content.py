"""The text of the in-application guide."""

from __future__ import annotations

from dataclasses import dataclass


@dataclass(frozen=True, slots=True)
class HelpSection:
    heading: str
    paragraphs: tuple[str, ...]


@dataclass(frozen=True, slots=True)
class HelpTopic:
    slug: str
    title: str
    summary: str
    screenshot: str
    sections: tuple[HelpSection, ...]


HELP_TOPICS = (
    HelpTopic(
        "overview",
        "Making a card",
        "Seven short pages and a summary, then the card is built and written.",
        "installer-machine.png",
        (
            HelpSection("The pages", (
                "Each page asks about one thing: the machine, the remote "
                "display, the control port, the optional parts, the network, the ROMs and "
                "discs, and the card. "
                "The summary shows everything chosen. Back changes an "
                "answer; Next is off until the page is valid and says why.",
                "Enter is Next and Escape is Back.",
            )),
            HelpSection("Machine", (
                "The machine that starts at boot. Only machines whose ROMs "
                "are present are listed. The others stay on the card and can "
                "be chosen from the emulator's menu.",
            )),
            HelpSection("Case", (
                "Pick the case the Pi is in, if it has a power switch, a "
                "reset button, an LED or a fan the emulator can use. The "
                "RetroFlag cases need their safe-shutdown switch on. Pi "
                "pins are fixed by the case; a plain fan uses the fan pin "
                "below.",
            )),
            HelpSection("Cooling fan", (
                "Optional. Leave the pin blank unless a fan is wired to a "
                "GPIO pin; the pins accepted are 4, 5, 6, 12 to 14, 16 to 27 "
                "and 45.",
            )),
            HelpSection("Status bar", (
                "A row of lights along the bottom of the screen: power, the "
                "lock keys, each drive with its track, the tape, the SD card "
                "and the speed. On by default. Off hides it; Only on "
                "activity shows it while a drive, the tape or the card is "
                "busy. It can be changed later from the menu.",
            )),
        ),
    ),
    HelpTopic(
        "remote",
        "Remote display and network",
        "See the Pi's screen from another computer.",
        "installer-network.png",
        (
            HelpSection("Remote display", (
                "The Pi serves its screen over VNC on port 5900. A password "
                "of 1 to 8 characters is optional but advised. VNC traffic "
                "is not encrypted: keep it on a trusted network.",
            )),
            HelpSection("Wi-Fi", (
                "Ethernet needs nothing more. For Wi-Fi, choose it here and "
                "give the network name, the passphrase and a two-letter "
                "country code. The network must be WPA2-PSK. The passphrase "
                "is stored hashed on the card.",
            )),
        ),
    ),
    HelpTopic(
        "control",
        "Control port",
        "Let another computer run and debug the Pi.",
        "installer-network.png",
        (
            HelpSection("Control port", (
                "Off by default. When on, a computer on the network can "
                "load programs and read the machine, after logging in with "
                "the password, which is 8 to 32 printable characters with "
                "no spaces. The password is kept in a private file while the "
                "card is built and is not shown in the summary.",
            )),
            HelpSection("Firmware commands", (
                "Off by default. Allowing them lets a logged-in computer "
                "replace the kernels and boot files on the card. Use it for "
                "development cards only.",
            )),
            HelpSection("Quiet connections", (
                "Only a few connections fit at once. When the port is full, "
                "a connection that has been quiet for this many seconds "
                "(5 to 3600, default 30) is dropped to let a new one in.",
            )),
        ),
    ),
    HelpTopic(
        "pi_clock",
        "Pi clock",
        "Run the Pi faster than its rating, at your own risk.",
        "installer-network.png",
        (
            HelpSection("Warning", (
                "Raising the Pi clock runs the board beyond its rated speed. "
                "It can cause crashes, corrupt the card, shorten the life of "
                "the board or damage it. It needs adequate cooling and a good "
                "power supply. Any damage or loss is your own responsibility; "
                "this project accepts none.",
            )),
            HelpSection("Steps", (
                "Standard changes nothing. Mild, medium and high write a "
                "higher clock for each board the card carries; each board has "
                "its own values, listed in the user guide. This is the "
                "board's own clock, not the emulated CPU overclock. Next is "
                "available for a raised step only once the box is ticked. "
                "To undo it, delete the Pi clock lines from config.txt on "
                "the card.",
            )),
        ),
    ),
    HelpTopic(
        "parts",
        "Optional parts",
        "Things that cannot be shipped with the emulator.",
        "installer-parts.png",
        (
            HelpSection("What they are", (
                "The MasterSD ROM is built from the MMFS source, which has "
                "no licence file, so it is fetched and checked against a "
                "pinned checksum and built on this computer.",
                "Nothing is downloaded unless you switch the part on. If a "
                "program is missing or a download does not match, the card "
                "is built without the part and the log says why.",
            )),
        ),
    ),
    HelpTopic(
        "contents",
        "ROMs and discs",
        "What goes on the card besides the emulator.",
        "installer-contents.png",
        (
            HelpSection("Defaults", (
                "The ROMs come from the roms folder of the repository and "
                "the disc collection from mmc/BEEB.MMB. Change either, or "
                "turn the discs off. Most people press Next.",
                "Boot disc copies a disc image (.ssd, .dsd, .adf, .adl, .adm, "
                ".hfe or .fsd) to the card and starts it at power-on, as SHIFT+BREAK "
                "does. Leave it empty to start at the prompt.",
                "Use the kernels already built skips the kernel build. Leave "
                "it off unless the kernels are up to date.",
            )),
        ),
    ),
    HelpTopic(
        "writing",
        "Writing the card",
        "Choose the card, check the summary, write.",
        "installer-summary.png",
        (
            HelpSection("The card", (
                "Only removable, USB or MMC disks that are not mounted and "
                "are not the running system are offered. Others are listed "
                "under Not offered with the reason. To write a card that "
                "is mounted, unmount it first.",
                "Save an image file instead builds the image without "
                "writing it, for another program to write.",
            )),
            HelpSection("Writing", (
                "The build runs as you. The write asks for your password "
                "through pkexec and runs a small helper, nothing else, as "
                "root. The card is read back and compared before the "
                "installer says it worked.",
            )),
        ),
    ),
    HelpTopic(
        "problems",
        "Troubleshooting",
        "When something is missing or fails.",
        "installer-done.png",
        (
            HelpSection("No machine is listed", (
                "No machine has its ROMs. Put the ROM files in the roms "
                "folder of the repository, or choose another ROM folder on "
                "the ROMs and discs page.",
            )),
            HelpSection("My card is not offered", (
                "Open Not offered on the Card page for the reason, then "
                "Refresh after fixing it.",
            )),
            HelpSection("The build fails", (
                "The kernels need the aarch64 toolchain. The log on the "
                "working page shows the failing step.",
            )),
            HelpSection("The Pi shows nothing", (
                "Use HDMI0, the socket beside the power input; the other HDMI "
                "socket stays blank. With no display, connect a VNC viewer "
                "to the Pi on port 5900.",
            )),
        ),
    ),
)
