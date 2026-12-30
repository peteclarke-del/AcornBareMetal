# Security policy

## Supported versions

| Version | Security fixes |
| --- | --- |
| Current `main` branch | Yes |
| Latest published release | Yes |
| Older tags and unmaintained branches | No |

## Reporting a vulnerability

Do not open a public issue for a suspected vulnerability. Use GitHub's private
[Report a vulnerability](https://github.com/peteclarke-del/AcornBareMetal/security/advisories/new)
workflow. If that is unavailable, contact the repository owner privately using
the address on the maintainer's GitHub profile. Include the affected commit,
the Pi model or host system, and a minimal reproduction using files you may
lawfully share.

You should receive an acknowledgement within five working days. Disclosure
timing will be coordinated with the reporter. These are response targets, not
a service-level agreement. This project does not operate a bug bounty.

Reports are especially useful for memory-safety defects in the parsers for
disc, tape and MMC images and the configuration file, the control port and
VNC protocol parsers and their authentication, writes outside the emulated
machine's own image files, and USB input handling.

## What the emulator does and does not do

- It reads ROMs, disc images and configuration from the SD card and writes the
  disc, tape, MMC and CMOS images, `config/acorn.ini`, `ACORN.LOG` and
  `roms/INDEX.TXT`.
- The emulated machine sees only its own discs, tapes and MMC container.
- The remote display serves the screen over VNC on port 5900 and accepts keys
  and the viewer's clipboard. It is on by default and unencrypted, and is
  password-protected only when `remote_password` (1 to 8 characters) is set.
- With the network on it sends one SNTP query (UDP port 123, a fixed 48-byte
  packet) to `ntp_server`, `pool.ntp.org` by default, at start-up and then
  hourly, and uses the time in the reply. The only variable field is a
  scrambled counter that matches the reply to the query; nothing about the
  machine or its settings is sent. `ntp = off` stops it.
- A card built with `--pi-clock` above standard (or the installer's Pi clock
  page) runs the board faster than its rated speed. That can cause crashes,
  corrupt the card, shorten the life of the board or damage it, and it needs
  adequate cooling and a good power supply. The builder asks for explicit
  acceptance, and any damage or loss is the user's own responsibility; this
  project accepts none.
- The control port on 6500 is off by default. When on, it needs a password of
  8 to 32 characters, and a client that has logged in can read and write files
  on the card. A card built with `--control-firmware` also lets it replace
  kernels and boot files.
