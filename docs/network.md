# Network

The remote display (VNC, port 5900) and the control port (6500, `control.md`) run over Ethernet or Wi-Fi. The network
comes up in a background task, so the emulation and the menu start at once
and a Pi with no cable and no Wi-Fi still boots; the remote display begins
when the link comes up.

## Choosing the link

`link` in `config/acorn.ini` picks the link:

| Value | Meaning |
| --- | --- |
| `auto` (default) | Wi-Fi when the card holds a Wi-Fi network (`config/wpa_supplicant.conf` with an `ssid` and a `country`) and the Wi-Fi chip starts, else Ethernet. |
| `ethernet` | Ethernet only. The Wi-Fi chip is never started. |
| `wifi` | Wi-Fi only. If it cannot start, the remote display stays off and the menu says why. |

The choice is made once at start-up and cannot change while the Pi runs: the
network stack binds to one device. With `auto`, a card that holds a Wi-Fi
network uses it even when a cable is plugged in; set `link = ethernet` (or
`tools/make_card.py --link ethernet`, or do not give the card a network) to
prefer the cable.

The Display and remote page of the F11 menu shows the link in use and its
state: `Wi-Fi 192.168.1.5:5900`, `Wi-Fi, connecting`, `Wi-Fi, getting an
address`, `Ethernet: waiting for an address, 42 s` (also `no link`, `no network device`), or the reason there is none
(`Wi-Fi: no firmware on the card`, `Wi-Fi: no network device`, `Wi-Fi: no
network configured`, `Wi-Fi: supplicant failed`, `Wi-Fi: not in this build`). The serial log has the same reasons.

## Setting up Wi-Fi

`tools/make_card.py` asks, after the VNC questions, whether to use Wi-Fi, and
if so for the network name, the passphrase (not echoed) and the two-letter
country code (such as `GB` or `US`). The country is required: the radio will
not scan without it. Without a terminal, or to skip the questions:

```sh
tools/make_card.py --wifi-ssid "Home" --wifi-country GB \
    --wifi-pass-file ~/.wifi-pass --device /dev/sdX
```

`--wifi-pass PASSPHRASE` also works but shows in the process list. The
passphrase is 8 to 63 printable ASCII characters and the name 1 to 32 bytes.
`--link auto|ethernet|wifi` writes the `link` setting.

The card gets:

- `config/wpa_supplicant.conf`, with the network name in hex and the key as
  the 64-digit hash `wpa_passphrase` would print (PBKDF2-HMAC-SHA1, 4096
  rounds, salted with the name). The passphrase itself is never written. The
  hash still lets anyone with the card join that network, so treat the card
  like the passphrase.
- `firmware/`, the Wi-Fi chip's firmware with its licences (`LICENCE.cypress`,
  `LICENCE.synaptics`) and a `SOURCE` note. `tools/wifi_firmware.py` fetches
  it once into `build/firmware/wifi/` from RPi-Distro/firmware-nonfree at the
  commit Circle's own firmware makefile pins, and checks each file against
  its SHA-256. `--wifi-firmware DIR` names another cache folder, for
  fetching ahead of time. The firmware is not free software and is never
  committed; see [third-party notices](third-party.md).

To change the network on a written card, edit `config/wpa_supplicant.conf`
by hand, or rebuild the card. A hidden network works (the file sets
`scan_ssid=1`).

## What works

- WPA2-PSK (CCMP) networks, including WPA2/WPA3 transition networks. WPA3-only
  networks and open or enterprise networks are not supported.
- Pi 4 and 400, Pi 5 and Pi 500 share the 43455 chip; the firmware for the
  Pi 5 is on the card under the `raspberrypi,5-model-b` names Circle asks
  for. The Pi 500 uses the Pi 5 kernel and so the same names, and reads its
  MAC address from the same device tree node.
- A wrong passphrase or an out-of-range network leaves the link `Wi-Fi,
  connecting`; the supplicant keeps scanning and nothing is logged. The link
  stays Wi-Fi until the Pi is reset. A card with a stale Wi-Fi config and a
  cable therefore gets no remote display: delete `config/wpa_supplicant.conf`
  or set `link = ethernet`.
- The card carries the firmware for the 43455 (Pi 3B+, 4, 5, 500), 43430
  (Pi 3B) and 43456 chips. The Pi 3 build has the driver, and its SD card already uses the
  SDHOST controller the Wi-Fi chip needs, but Wi-Fi on the Pi 3 has not been
  tested on hardware. Use Ethernet there if it does not come up.
- QEMU has no Wi-Fi chip, so the Wi-Fi path is built and linked in the tests
  but runs only on a real Pi. The raspi3b QEMU kernel does not include the
  driver.

## Timing

The driver, the supplicant and the network stack run as cooperative tasks on
core 0 beside the emulation loop, which yields once a field. A small patch to
Circle's Wi-Fi addon (`tools/circle-patches/wlan-sleep.patch`) makes its waits
of a millisecond or more sleep in the scheduler, so firmware load and the
chip's reset delays do not hold the 50 Hz machine. The serial statistics line
reports the worst start delay of a field; compare it with Ethernet during
connection if a field drops.

## Watching the network

`src/frontend/bbc_netwatch.c` holds the state of the network: no device, link
down, waiting for an address, up. A task polls the device twice a second and
logs each change with the speed, address, gateway, DNS, lease and how long it
took. The log lines are in `ACORN.LOG` and on the serial port.

`tools/circle-patches/net-watch.patch` gives the watchdog something to act
with. Circle's DHCP client otherwise gives up for good on some errors and sits
out 60 s after a failed exchange; with the patch it retries every 10 s, can be
told to restart at once (`CDHCPClient::Restart`), and reports its attempts and
lease. The Pi 4 Ethernet driver restarts negotiation after a failed gigabit
master/slave resolution, at most once every 10 s because negotiation takes a
few seconds, and reports the link as up only once the MAC has been set up from
a complete read of the PHY; one failed read on a link that is up does not drop
it. The watchdog itself renegotiates the link once per outage, at the third
DHCP restart and only when no frame has arrived, because bouncing the port makes a switch wait again before it
forwards. `CmDNSPublisher::Announce` sends the
published services again. Without the patch the watchdog still logs, and the
code that needs it is compiled out (`CIRCLE_NET_WATCH`). Rebuild Circle with
`tools/build_circle.sh` after pulling the patch.

`tools/circle-patches/netdhcp-server.patch` makes the DHCP client take the
answer to its request only from the server whose offer it accepted. On a
network with a second DHCP server, Circle otherwise takes that server's NAK as
the answer and never gets an address. The offered address, the server that
offered it and any answer that was ignored are logged.

`tools/circle-patches/macb-tx-restart.patch` is for the Pi 5 and Pi 500's
Ethernet, the Cadence MAC in the RP1. A transmit start written just as the
transmitter stops is lost. The frame then waited in the ring until the next
send overwrote it, and TCP sent it again a second later: about one control
reply in fifty took a second on a Pi 500. The driver now starts the
transmitter again when a queued frame has not gone and the transmitter is
idle, as `macb_tx_restart` does in Linux.

## Building

`tools/build_circle.sh` builds Circle's Wi-Fi driver and the wpa_supplicant
port for every target except the QEMU raspi3b one. The supplicant sources are
Circle's `addon/wlan/hostap` submodule; the script fetches it when it is
empty, and when that fails it prints the command to run:

```sh
git -C external/circle submodule update --init addon/wlan/hostap
```

The Wi-Fi libraries add about 0.45 MB to each kernel, well inside the
8 MB the build gives Circle for a kernel.

### The driver in every kernel

Every Pi kernel (`make pi-kernels`, `make release-kernels`, the cards from
`tools/make_card.py` and the installer) includes the Wi-Fi driver. The chip
driver in `addon/wlan` is Plan 9 code under the MIT licence (see
`docs/third-party.md`). `make release-kernels` copies the kernels to
`build/release/`: `kernel8.img`, `kernel8-rpi4.img` and `kernel_2712.img`.
Every kernel logs `network: Wi-Fi driver built in` at start-up, except the
QEMU kernel, which has no chip and logs `not built in`; with `link = wifi` its
menu says `Wi-Fi: not in this build`.

The chip's firmware is fetched when `make_card.py` builds a card with a
network name. If it cannot be fetched, the card is built without it and the
command prints `note: no Wi-Fi firmware on the card, Wi-Fi will not work`.
The network name and password are still on the card. The Pi boots and runs
over Ethernet; with `link = wifi` the menu and the log show `Wi-Fi: no
firmware on the card`. Build the card again once the firmware is available:
`tools/wifi_firmware.py --cache DIR` fetches it, and `--wifi-firmware DIR`
makes `make_card.py` use it. The firmware goes on a card only together with a
network name (`--wifi-ssid`); it cannot be added by editing the config.

## Remote display

The remote display is on by default. With `remote = off` in `config/acorn.ini`
(or "Remote display" in the menu, or `--remote off` to `make_card.py`) it stays
off. When it is on the Pi brings up its network in a background task and
serves the screen over VNC (RFB 3.3 to 3.8) on port 5900, through Wi-Fi when
the card holds a network (WPA2-PSK), else through the USB Ethernet of the 3B+
or the on-board Ethernet of the Pi 4, 5 and 500; `link = auto|ethernet|wifi`
chooses (see "Choosing the link" and "Setting up Wi-Fi" above). Set `remote_password` (1
to 8 characters) to require VNC authentication; without one any viewer on
the network gets in. Failed VNC logins count with the control port's: five
from one address refuse that address on both ports for a minute, longer
after repeats (`control.md`). The address comes from DHCP unless `ip`, `netmask`,
`gateway` and `dns` are set, and the machine announces itself by mDNS as
`acorn.local` (change it with `hostname`). The Display and remote page shows
the link in use and its address once the network is up. Ten seconds and a
minute after the machine starts, and each time the menu opens, the Pi writes
`ACORN.LOG` to the card: Circle's messages since boot
(USB, SD card, network, DHCP) and a last line with the state of the link,
which is the place to look when a viewer cannot connect. The log is also
written when the network first comes up and when a wait or the watchdog gives
up on it.

A task watches the network device twice a second and logs every change: link
up (with speed and duplex), the address with its mask, gateway, DNS and lease,
and how long it took. While there is no address it restarts the DHCP exchange
after 8, 16 and 32 s and every 30 s after that (once per outage, at the third
restart and only if no frame has arrived, it also renegotiates the Ethernet
link), and says "still waiting" every
10 s for the first minute and every 30 s after. When the address arrives a
notice shows `Network up: 192.168.0.16, acorn.local` (kind `network`, so the
notice settings apply), and a minute without a network gives one `Network
still down after 60 s: no address` notice (or `no link`, `no device`). Services are announced by mDNS again each time the address
is back.

With `net_wait = on` (or "Wait for network at boot" on the Display and remote
page, or `--net-wait` to `make_card.py`) the boot screen holds the start until
the network is up, counting "Waiting for the network, 7 s". It gives up after
`net_wait_timeout` seconds (20 by default, 1 to 120) and starts the machine
anyway; any key press skips the wait. When the device cannot start (no
Ethernet, Wi-Fi without firmware or a network) it gives up at once and the
notice says why. The wait is off by default and adds
nothing to a boot when it is off.

### The clock

The Pi has no battery clock, so the Master 128's clock starts at 2000-01-01
unless something sets it. Once the network holds an address, a task sends one
standard SNTP query (UDP port 123, 48 bytes, the transmit field holds a
scrambled counter, nothing about the machine) to `ntp_server` (`pool.ntp.org` by default; a name or an address,
with `:port` for a server on another port). It sets the board clock from the
reply and, the first time, corrects the running Master's clock between fields;
later replies, once an hour, adjust only the board clock so a program never
sees the time step. A reply that is short, from the wrong server, not from a
synchronised server, that dates from before 2026, or that does not answer this query is refused. SNTP is not authenticated: a host that can answer from the server's address and port with the right 64-bit counter can set the clock, so use `ntp = off` and `rtc set` on a network you do not trust. With no
answer it tries again after five minutes.

The Master's clock holds local time, so `timezone` gives the offset from UTC in
minutes (`-300`, `330`), or `uk` for GMT with British Summer Time. `ntp = off`
never sends the query. With `ntp` left out the query is sent when the network
is on (remote display or control port) and a failure is only logged and shown
once as a notice; with `ntp = on` the network is started for it and a failure
also appears in the problem list. `make_card.py` writes them with `--ntp`, `--ntp-server` and `--timezone`. A clock set with `rtc set` on the control
port is the time of record from then on and the query stops. The "Clock source" row on
the Display and remote page, and `rtc` and `machine info` on the control port,
say where the clock came from (`network`, `set by hand` or `default`; on the
control port `network`, `hand` or `default`).

### The network did not come up

1. Read `ACORN.LOG` on the card. The `net:` lines say how far it got: `no
   network device` (the board has no usable Ethernet or the driver failed),
   `network link down` (cable or switch), `waiting for an address` (link but
   no DHCP answer) or `network up`.
2. Try the address, not the name. mDNS names come and go; the `network up:`
   line holds the address for a viewer or `ssh` tunnel.
3. A link with no address usually means the switch has not started forwarding
   or DHCP is slow. The watchdog keeps restarting the exchange, so waiting a
   minute often is enough; set `net_wait = on` so the machine does not start
   until the network is there, or give the board a fixed `ip`.
4. If the log shows `Master/Slave resolution failed`, the gigabit link did not
   negotiate; the driver restarts negotiation, and a different cable or a
   100 Mbit switch port is the quick check.

The restarts need `tools/circle-patches/net-watch.patch`, which
`tools/build_circle.sh` applies: rebuild Circle after pulling it. The Pi 4
link handling in the patch can only be confirmed on a Pi 4; everything else is
checked by `make unit` and `make qemu-net`.

VNC traffic is not encrypted, so reach the Pi from elsewhere through an SSH
tunnel to a host on its network:

```sh
ssh -L 5900:acorn.local:5900 user@gateway-host
vncviewer localhost:5900
```

Viewer keys map by character, not position: typing `"` gives `"` whatever
the viewer's layout. F1 to F9 are f1 to f9, F10 is f0, F12 and Pause are
BREAK, End is COPY, and F11, Alt+M or a two second hold of BREAK opens the
menu, which works from the viewer as it does on the Pi. Clipboard text
pasted into the viewer is typed into the machine, with newlines as RETURN.
Sound stays on the Pi's HDMI.

Encoding runs on core 3; the emulation loop only draws the frame into a
canvas and hands it over, skipping a field when core 3 is still busy, and
the network task gets a short turn once a field. The serial log prints a line every 250 fields with the busiest field
time, the worst start delay and `idle`, the share of that time core 0 spent
asleep between fields; `resyncs` above zero there means the machine
fell behind real time. The same line gives the ARM clock and temperature,
`cores idle A/B/C%` (the share of the window that cores 1 to 3 slept) and
`wakes A/B/C` (how many times each woke); a core with nothing to do shows
close to 100% and no wakes. `counter N MHz` appears when the counter that
times the sleeps does not run at the rate the CPU reports; the idle shares
use the measured rate.

To compare boards or settings, the control port's `health` command reports
`core_idle`, `core_wakes` and the last five minutes of temperature, ARM clock
and core 0 idle, 5 seconds apart (`tools/acorn_remote.py health`).
