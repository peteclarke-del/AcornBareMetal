# Card installer window

`installer/` holds a GTK 4 and libadwaita front end for `tools/make_card.py`.
The window asks, builds and writes; every rule about settings, disks and the
write itself is the command line's, so the two refuse the same things.

## Pages

| Page | Asks |
| --- | --- |
| Machine | The machine that starts at boot, only those with their boot ROM; and the status bar (Off, On, Only on activity), passed as `--status-bar` only when it is not Off |
| Remote display | VNC on or off, then the password and host name |
| Network | Ethernet or Wi-Fi, then network name, passphrase and country; the Wi-Fi driver switch |
| ROMs and discs | The ROM folder, the MMB file, and whether to reuse built kernels |
| Card | A disk from the list, or an image file |
| Summary | Nothing; shows the choices and starts the run |
| Working, Done | Nothing; progress, log, the result and what to do next |

`flow.py` holds the page order and which settings problems belong to which
page, so Next is allowed exactly when `make_card.check_settings` and the other
checks in `settings.problems` accept that page. `steps.py` has the five
question pages, `run_pages.py` the summary, progress and result, and
`window.py` the navigation.

## Build and write

`run.py` runs `make_card.py ... --progress-json` as the user, then, for a card,
runs the write helper through `pkexec`. A cancel stops the build, or the
password prompt; once the helper reports that it is writing it is refused.
The image is built in a private cache folder and removed when the run ends or
the window closes. The helper is told the size and model that were confirmed,
and refuses a different disk that has taken the same name. The Wi-Fi
passphrase and the remote password go to the build in private files
(`--wifi-pass-file`, `--remote-password-file`), never on a command line.

`--progress-json` adds one JSON object per line to the normal output:
`{"type": "step", "value": "kernel pi4"}` and `{"type": "fraction", "value":
0.25}`. Every other line is log text.

`write_helper.py` is the only program that runs as root. It accepts only
`--image`, `--device` and `--progress-json`, opens the image without following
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
