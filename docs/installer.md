# Card installer window

`installer/` holds a GTK 4 and libadwaita front end for `tools/make_card.py`.
The window asks, builds and writes; every rule about settings, disks and the
write itself is the command line's, so the two refuse the same things.
Start it with `installer/acorn-pi-installer` or `make installer`;
`make install-installer` adds a launcher entry for the current user.

## Pages

| Page | Asks |
| --- | --- |
| Machine | The machine that starts at boot, only those with their boot ROM; the status bar (On, Off, Only on activity), passed as `--status-bar` only when it is not On; the case, passed as `--case` unless it is No case; and the cooling fan's GPIO pin, blank for none (`--fan-pin`; a plain fan needs it) |
| Remote display | VNC on or off, then the password (1 to 8 characters) and the host name (letters, digits and hyphens, up to 31) |
| Control port | Off, or the control password (8 to 32 characters), whether firmware commands are allowed (`--control-firmware`) and the eviction time in seconds, 5 to 3600 (`--control-evict-seconds`, passed only when not 30) |
| Pi clock | Standard, or a raised step (mild, medium, high) for the board's own clock, with the warning in full and a box to tick before Next is enabled (`--pi-clock`, `--pi-clock-risk-accepted`); see the user guide |
| Optional parts | Which optional parts to add (the MasterSD ROM), each with its licence and source; see below |
| Network | Ethernet or Wi-Fi, then network name, passphrase and country (Wi-Fi only with the remote display on); and the clock: whether to set it from the network, the time server and the time zone (minutes from UTC, or `uk`) |
| ROMs and discs | The ROM folder, the MMB file, an optional boot disc (`--boot-disc`) and whether to reuse built kernels | With the Electron among the machines the card builder looks for the Plus 3's ADFS ROM (`ELKADFS.ROM`, from the ROM folder or the user's `ADFS v1.00 (1983)(Acorn).rom`) and the log warns when it is missing.
| Card | A disk from the list, or an image file |
| Summary | Nothing; shows the choices and starts the run |
| Working, Done | Nothing; progress, log, the result and what to do next |

## Optional parts

`tools/parts.py` lists the parts, shared by the installer and `make_card.py`
(`--list-parts` prints them). Each has a name, what it enables, a licence
note and a pinned download that is built on this computer. Nothing is fetched
unless the part is switched on (`--with PART` on the command line); a program
that is missing, an offline machine or a checksum that does not match leaves
the card built without the part, and the log says why. The page shows each
part's licence and source and the programs this computer lacks, and never
blocks Next.

| Part | What is fetched, from where | What is built |
| --- | --- | --- |
| `mastersd-rom` | The MMFS source archive of the `dmcoles/MMFS` fork at commit `97927fa932bbc93d2c5ec479fda3fbfa87c73b46`, from `https://codeload.github.com/dmcoles/MMFS/tar.gz/<commit>`, SHA-256 `018fc316e4e55ef3d3e3e38e7f87aa06b95e5f5de0f30be9242c555d83a084e7` | `top_MSD.asm` with BeebAsm, written to `roms/BBC Master/MASTERSD.ROM`. Without BeebAsm, `--with-file mastersd-rom=PATH` takes a ROM you already have (16 KB, checked for a sideways ROM header) |

The MMFS fork has no licence file, so its source is never kept in this
repository or on the card: it is fetched to the cache, built there and the ROM
alone goes on the card. Downloads are cached in
`$XDG_CACHE_HOME/acorn-pi/parts` (`~/.cache/acorn-pi/parts`), verified before
and after each use, and written to a temporary file and renamed, so a failed
download leaves no partial file. A BeebAsm installed as a snap reads only
visible folders in your home, so with it set `TMPDIR` to one.

`flow.py` holds the page order and which settings problems belong to which
page, so Next is allowed exactly when `make_card.check_settings` and the other
checks in `settings.problems` accept that page. `steps.py` has the seven
question pages, `run_pages.py` the summary, progress and result, and
`window.py` the navigation.

## Build and write

`run.py` runs `make_card.py ... --progress-json` as the user, then, for a card,
runs the write helper through `pkexec`. A cancel stops the build, or the
password prompt; once the helper reports that it is writing it is refused.
The image is built in a private cache folder and removed when the run ends or
the window closes. The helper is told the size and model that were confirmed,
and refuses a different disk that has taken the same name. The Wi-Fi
passphrase, the remote password and the control password go to the build in
private files (`--wifi-pass-file`, `--remote-password-file`,
`--control-password-file`), never on a command line.

`--progress-json` adds one JSON object per line to the normal output:
`{"type": "step", "value": "kernel pi4"}` and `{"type": "fraction", "value":
0.25}`. Every other line is log text.

`write_helper.py` is the only program that runs as root. It accepts only
`--image`, `--device`, `--size`, `--model` and `--progress-json`, opens the image without following
links, and calls `make_card.write_device`, which re-checks the disk, opens it
exclusively, writes, and compares SHA-256 on read-back. From a checkout there
is no polkit policy, so pkexec shows its generic prompt with the helper's
path.

## Tests

```
python3 -m unittest discover -s installer/tests -t installer   # make installer-test
ACORN_INSTALLER_REQUIRE_GTK=1 xvfb-run -a make installer-test
```

Without a display the window tests are skipped. The write is never run for
real: the tests replace the build and write jobs with fakes.

`installer/tests/shots.py` redraws the screenshots in `docs/images` and the
guide's copies from the real window, using made-up disks.
