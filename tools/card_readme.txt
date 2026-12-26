Acorn emulator card
===================

Where things are on this card:

  roms/        ROM images. The emulator reads them from here: system ROMs,
               character sets and sideways ROMs. Folders below roms/ say
               which machine a ROM is for. roms/INDEX.TXT lists what is
               there, so starting the menu is quick; the Pi keeps it up to
               date when you add or remove ROMs.
  software/    Your own files.
    discs/     Disc images (.ssd, .dsd, and the other formats the emulator
               reads) for the disc drives.
    tapes/     Cassette images (.uef, .csw, .wav and .cass). The menu
               inserts, rewinds and ejects them (Disc drives), and a
               save goes onto the end of a .uef.
    mmc/       The MMB container (BEEB.MMB) for the MMC card.
  config/      acorn.ini, the saved settings.
  nvram/       Battery-backed RAM kept between runs.
  firmware/    Wi-Fi chip firmware with its licences, and the licence of
               the Wi-Fi driver in the kernels (LICENCE.plan9).

The root holds only what the Pi needs to start: its firmware, the kernels,
config.txt, cmdline.txt and this file.

Press F11, or hold BREAK for two seconds, to open the menu. Under Disc drives
the file browser opens in software/discs, and in software/mmc for the MMC
card. Copy a disc image there from another computer and attach it from the
menu.

Cards made before this layout kept the ROMs at the root. They still work:
a ROM that is not found in roms/ is looked for at the root.
