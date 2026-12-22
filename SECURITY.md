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
disc, tape and MMC images and the configuration file, writes outside the
emulated machine's own image files, and USB input handling.

## What the emulator does and does not do

- It reads ROMs, disc images and configuration from the SD card and writes
  only to the image files and CMOS store it is configured to use.
- The emulated machine sees the MMC container and disc images, never the Pi's
  own filesystem.
- It has no network stack and sends nothing off the device.
