# Troubleshooting

Problems found while the machine starts are listed on screen, on the remote
display and in `ACORN.LOG` on the card. A clean start shows nothing.

- If the machine can still start, the list stays up until a key is pressed or
  15 seconds pass, longer lists a page at a time. The key is not passed to the
  machine.
- If it cannot, the list stays up and any key (or F11) opens the menu.
- With no system ROM at all the page is a first-run page instead: the folders
  and file names each machine expects, what was found for the chosen one and
  the remote display address. It reads the same with no keyboard fitted.
- The control port lists the same problems with the `problems` command (see
  [control.md](control.md)), also while the menu is open or no machine is
  running.
- After a panic the kernel tries to leave `CRASH.TXT` on the card: the cause,
  the build, the uptime and the end of the log. The next start lists it as a
  warning. `log last` on the control port reads it and `log last clear`
  deletes it. The board does not restart by itself; a panic that cannot reach
  the card leaves only the end of the log on the serial port.

Each entry names what is wrong, the file and line when there is one, and the
fix. The tables give the same texts.

## acorn.ini

Lines that are not understood are skipped; the rest of the file is used. The
list shows the line number and the line.

| Message | Cause and fix |
| --- | --- |
| Section header not understood | A `[` line with no closing `]` or no name. Write `[modelb]`, `[bplus]`, `[master128]` or `[electron]` on a line of its own. |
| Unknown machine section | The name in brackets is not a machine. The settings under it are skipped. |
| Line is not a setting | No `=` on the line. Write `name = value`, or start a comment with `#`. |
| Name or value too long | A name is up to 31 characters and a value up to 255. |
| Setting not known | The name is misspelt or not a setting. Save the settings from the menu to see the names. |
| Value not accepted | The setting does not take that value. The menu shows the choices. |
| Expansion left out: it cannot be fitted with the others | The file asks for a set that does not fit together, such as a cartridge without the Plus 1 or an ElkSD64 with the Plus 1. The line shows the item and the reason. The first item that fits, in the order Plus 1, Plus 3, AP5, First Byte, Ramtop cards, boards and add-ons, then cartridges, is kept. Change the set in the menu and save. |
| Setting skipped: its section header is wrong | The header above it was bad, so the setting has no machine. |

## ROMs and add-ons

| Message | Cause and fix |
| --- | --- |
| System ROM not found | The file named for the machine is not on the card. Copy it there, or choose another in the menu under ROMs. Without one the machine cannot start. |
| System ROM is the wrong size | The size found is shown. Use a whole image: 16 KB or 32 KB for the Model B, B+ and Electron, 128 KB for the Master 128. |
| System ROM is not an operating system image | A 16 KB, 32 KB or 128 KB file has no reset vector in its top 16 KB, so it is a language or filing system ROM, or damaged. |
| ROM not found; its slot is empty | A sideways ROM or cartridge named in the settings is missing. Copy it, or take it out of the ROM list. |
| ROM is the wrong size; its slot is empty | A sideways ROM is 8 KB or 16 KB, a cartridge ROM 16 KB or 32 KB. |
| ROM needs a carrier board; its slot is empty | A ROM larger than 16 KB sits on a carrier board that switches banks, and the image is not one the emulator knows, or its carrier is not emulated yet. Set `slotN_carrier` in `acorn.ini` (for example `cciword`) when you know the board, or use a whole image from the MAME BBC ROM list. |
| ROM file is only part of an image; its slot is empty | The file is half, or one 16 KB piece, of a carrier ROM (AMX Design and Inter-Word are 32 KB, and dumps of 16 KB are common). The detail names the whole image wanted. |
| ROM not loaded | The slot holds a cartridge, its bank is RAM on the fitted board, or there is nowhere to fit it; the reason follows. Move the ROM to a free ROM slot in the menu. |
| Hard disc image not found; the drive is not fitted | Copy the image to that name on the card, or choose another in the menu. |
| Hard disc image cannot be used; the drive is not fitted | The image must be a whole SCSI or IDE disc image with a size the controller accepts. |
| Tube not fitted: a ROM it needs is missing | The Tube needs a host ROM in the filing system or Plus 1, or a client ROM. The reason names which. |
| Plus 3 has no DFS ROM | The Plus 3 DFS ROM row is on and `ELKDFS.ROM` is not on the card, is not a 16 KB ROM, or bank 0 holds a cartridge or `slot0`. Copy the Electron DFS ROM to the card as ELKDFS.ROM, empty bank 0, or turn the row off. |
| Plus 3 has no ADFS ROM | The Plus 3 is on and no ADFS ROM is fitted or on the card. Copy the Electron ADFS ROM to the card as ELKADFS.ROM, fit one in the menu under ROMs, or turn the Plus 3 off. |
| Add-on not fitted | The board or machine cannot hold it, or the bus is full. The reason follows. |
| Not enough memory for an add-on | Turn off other add-ons or lower the RAM or JIM RAM size. |
| Not enough memory to create the machine | As above, then apply again from the menu. |

## The card

| Message | Cause and fix |
| --- | --- |
| The SD card could not be read | The card is not seated, is damaged, or does not hold a FAT32 or FAT16 boot partition first. Write it again with the card builder. |

## Disc, MMC and tape images

| Message | Cause and fix |
| --- | --- |
| Disc image not inserted | The file is missing, unreadable, or not a whole `.ssd`, `.dsd`, `.adf`, `.adm`, `.adl`, `.hfe` or `.fsd` image. |
| MMC image not attached | The file is missing, unreadable, or not a whole MMB image. |
| Tape image not loaded | The file is missing, or not a `.uef`, `.csw` or `.wav` tape. |

## Network and input

| Message | Cause and fix |
| --- | --- |
| No keyboard attached | Shown once the network has an address, with the remote display address. Plug in a USB keyboard, or use the remote display. |
| Remote display has no password | Anyone on the network can view and type. Set `remote_password` in acorn.ini. |
| Remote display not available | The port could not be opened or the Wi-Fi supplicant failed. The reason follows. Check the cable or the Wi-Fi settings and restart. |
| Control port not available | The port could not be opened. Check the network and restart. |
| Control port has no password | Anyone on the network has full access. Set `control_password` in acorn.ini. |

Network start-up messages (no link, waiting for an address, Wi-Fi without
firmware) are on screen as notices and in the log; see [network.md](network.md).

## Pi clock

| Symptom | Cause and fix |
| --- | --- |
| Crashes, a card that corrupts, or a board that will not boot after a card was made with `--pi-clock` | The raised clock is too much for this board or its cooling or supply. Put the card in a PC and delete the lines after `# Pi clock step` from `config.txt`, or rebuild the card with `--pi-clock standard`. |
| `LOW V` on the status bar, "Under-voltage" in the log | The supply cannot deliver the current. Use a 5 V 3 A supply (the official 27 W on a Pi 5), a shorter cable, or a lower step. |
| `THR`, "Throttled by the firmware" | The board is too hot. Add cooling, set `--fan-pin`, or use a lower step. |

## No picture

A Pi that was off, or switched away on an HDMI switch, when it started may get
no frame buffer. The serial port says `screen: no frame buffer; running
headless`. The emulator, the network, the control port and the remote display
keep working, so connect with a VNC viewer. Whether the firmware picks up a display
attached later has not been tried; the emulator does not retry. To get a picture
on the display, switch it to the Pi and reboot.

## Failures while running

A save that fails is reported as an error notice with the reason after a
colon, for example `game.ssd not saved: card is full`. The reasons are:

| Reason | Meaning |
| --- | --- |
| card not readable | The card is not mounted. Check it is a FAT card and seated. |
| card is write-protected | The card's lock switch is on. |
| card is full | No room for the file. The old file is kept. |
| card is full or the folder is full | The folder cannot take another entry. |
| card has no readable FAT file system | The card must be FAT or FAT32. |
| file or folder not found | A folder in the path is missing. |
| file is in use | Another process holds the file. |
| file name not valid | The name has characters the card layer refuses. |
| card error | The card did not respond or reported a read or write error. Try the card in a PC. |
| card write failed | The write failed for another reason. Try the card in a PC. |

A disc image, the saved settings, the ROM index and a tape that cannot be saved
are all reported this way. The machine keeps the copy in memory and tries
again.
