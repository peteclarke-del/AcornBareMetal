# Pi platform checks

The `phase0` runner that the host build runs also runs bare metal on the Pi
under Circle. It records the hardware proofs through the same test IDs and
writes the same JSONL report format as the host runner. The `pi3b.*` proofs
are for the 3B+ and fail on other boards with a message that names the board;
the live machine, which is what the card runs, does not use them.

## What the backend does

- Boots Circle in AArch64 on the Pi 3B+.
- Runs the shared runner with `--suite phase0 --report PH0PI.TXT` when the
  SD card FAT partition mounts. Without a mount, it runs with console output
  only and records `pi3b.sd_fat` as `FAIL`.
- Sends the JSONL lines and the summary to HDMI and the serial UART, and writes
  the same JSONL lines to `PH0PI.TXT` in the root of the SD card.
- Runs the C17 CPU, harness and 65C12 throughput proofs on the Pi too.
- Runs these hardware checks in `bbc_circle_check_proof` in
  `src/platform_circle/kernel.cpp`:

A proof's ID in the report is `phase0.platform.` plus the name below.

| Proof | Check on the board |
| --- | --- |
| `pi3b.boot` | Circle reports a Raspberry Pi 3B+. |
| `pi3b.hdmi_720p50` | Screen is 1280x720 and 100 real vertical-sync intervals average 20 ms (50 Hz). |
| `pi3b.audio_48k` | HDMI sound runs at 48 kHz stereo; each GetChunk block has 960 stereo frames (20 ms); measured rate is 48000 Hz within 2%; no gap above 30 ms in 1 s. |
| `pi3b.usb_hid` | USB keyboard and mouse input work, then both are unplugged and replugged, then input works again. |
| `pi3b.sd_fat` | Mounts the SD card's FAT volume, creates, writes, closes, reopens and verifies a 64-byte file on the SD card. |
| `pi3b.cores_timer` | Cores 1, 2 and 3 run work and acknowledge; 100 timer ticks are measured for interval jitter. |
| `pi3b.soak_30min` | 90,000 vsyncs (30 minutes) at 720p50 with no missed interval, no audio gap above 30 ms, and keyboard and mouse still present. |
| `pi5.hdmi50` | `NOT RUN` on a Pi 3B+; requires a Pi 5 board and Pi 5 build. |
| `pi5.services` | `NOT RUN` on a Pi 3B+; requires a Pi 5 board and Pi 5 build. |

`pi3b.soak_30min` takes 30 minutes and needs a USB keyboard and mouse. The USB
and audio proofs need a keyboard, a mouse and an HDMI display that reports audio
support. Follow the prompts on HDMI or the serial console.

A `NOT RUN` result is not a pass: the summary status is `INCOMPLETE` while any
check is `NOT RUN`.

## What you need

- Raspberry Pi 3B+ with a 50 Hz capable HDMI display that supports audio.
- USB keyboard and USB mouse.
- USB serial cable connected to the Pi UART, 115200 baud, 8N1 (recommended).
- FAT32 SD card with the Pi 3B+ firmware files (`bootcode.bin`, `start.elf`,
  `fixup.dat`).
- Circle 51.x built for AArch64 with multi-core enabled (see below).
- An AArch64 bare-metal toolchain. The default prefix is `aarch64-none-elf-`.
  Set `PREFIX64` if your toolchain uses another prefix.

## Build Circle

`tools/build_circle.sh` applies the patches in `tools/circle-patches/`, builds
the SD card, FatFs and Wi-Fi add-ons and sets the kernel size limit:

```sh
tools/build_circle.sh pi3
```

The tree is written to `build/circle-pi3`. `make pi-kernels` runs this for you.
The image build checks that `Config.mk` contains `ARM_ALLOW_MULTI_CORE` and
exits with an error if the library set is incomplete.

## Build the image

From the repository root:

```sh
make pi-phase0 CIRCLEDIR=build/circle-pi3
```

Or run the script directly:

```sh
tools/build_pi_phase0.sh build/circle-pi3
```

The script stages the build in `build/pi-phase0-VARIANT`, where VARIANT is
`pi3`, `pi4` or `pi5` for the board the Circle tree is configured for. It
writes `kernel8.img` for the Pi 3B+, `kernel8-rpi4.img` for the Pi 4 and
`kernel_2712.img` for the Pi 5 there. Given a Circle tree built by
`tools/build_circle.sh qemu`, it builds the QEMU image in
`build/pi-phase0-qemu` instead. That image reports as `qemu-raspi3b`, runs the
boot, SD/FAT and cores checks, and reports the HDMI, audio, hot-plug, soak and
throughput checks as `NOT RUN`. Set `PREFIX64=...` if needed, for example:

```sh
PREFIX64=aarch64-none-elf- tools/build_pi_phase0.sh build/circle-pi3
```

## Make the SD card

`make card` (`tools/make_card.py`, see the [user
guide](user-guide.md#making-a-card)) builds a whole card image for the live
machine and can write it to a card. For the platform checks, copy these files
to the root of the FAT32 partition:

```text
bootcode.bin
start.elf
fixup.dat
kernel8.img          (from build/pi-phase0-pi3/kernel8.img)
config.txt
cmdline.txt
```

`config.txt`:

```text
arm_64bit=1
kernel=kernel8.img
hdmi_group=1
hdmi_mode=19
disable_overscan=1
```

`hdmi_mode=19` selects 1280x720p50. `cmdline.txt` is one line:

```text
width=1280 height=720
```

## Run and read the results

1. Insert the SD card.
2. Connect HDMI, the serial cable, the USB keyboard and the USB mouse.
3. Power on the Pi 3B+.

The runner starts after Circle initializes the screen, serial port, timer, USB
host controller and SD card. It prints one JSONL line per test, then a summary
line. The counts in this example are illustrative:

```text
phase0 Pi runner starting
report file: PH0PI.TXT
{"suite":"phase0","id":"phase0.cpu.65c12_klaus_functional",...}
...
{"suite":"phase0","id":"phase0.platform.pi3b.boot","target":"pi3b","status":"PASS",...}
...
summary suite=phase0 target=pi3b total=23 pass=21 fail=0 not_run=2 error=0 status=INCOMPLETE
phase0 Pi runner complete
```

The file `PH0PI.TXT` in the SD card root has the same JSONL result lines as
the console and the same format as `phase0-host.jsonl`. The image reaches the
card through the FatFs add-on (`src/platform_circle/sdcard.cpp`), which
handles folders and long names. To make the
full JSON report format, use the same conversion as the host: each line is one
JSON object with `suite`, `id`, `target`, `status`, `detail` and optional
`metrics`.

During `phase0.platform.pi3b.usb_hid` the console prompts you to press a key,
move the mouse, unplug both, then replug both. The check fails after 60 seconds
without the requested event. During `phase0.platform.pi3b.soak_30min` the runner
prints progress once per minute and halts with the report at the end.

The Pi 5 proofs stay `NOT RUN` in this Pi 3B+ image. They run only from a Pi 5
image built and checked on a Pi 5 board.
