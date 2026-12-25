# Pi 3B+ platform checks

This guide builds the same C17 `phase0` runner as the host build and runs it
bare metal on a Raspberry Pi 3B+ with Circle. The Circle backend records the
Pi hardware proofs through the same test IDs and writes the same JSONL report
format as the host runner.

The Pi 4 and Pi 5 kernels (`make pi-kernels`) are the same runner. Its
`pi3b.*` checks are for the 3B+ and fail on other boards with a message that
names the board; the live machine, which is what the card runs, does not
use them.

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

| Proof ID | Check on the board |
| --- | --- |
| `pi3b.boot` | Circle reports a Raspberry Pi 3B+. |
| `pi3b.hdmi_720p50` | Screen is 1280x720 and 100 real vertical-sync intervals average 20 ms (50 Hz). |
| `pi3b.audio_48khz_960_samples` | HDMI sound runs at 48 kHz stereo; each GetChunk block has 960 stereo frames (20 ms); measured rate is 48000 Hz within 2%; no gap above 30 ms in 1 s. |
| `pi3b.usb_hid_hotplug` | USB keyboard and mouse input work, then both are unplugged and replugged, then input works again. |
| `pi3b.sd_fat` | Mounts the SD card's FAT volume, creates, writes, closes, reopens and verifies a 64-byte file on the SD card. |
| `pi3b.four_cores_timer` | Cores 1, 2 and 3 run work and acknowledge; 100 timer ticks are measured for interval jitter. |
| `pi3b.soak_30min` | 90,000 vsyncs (30 minutes) at 720p50 with no missed interval, no audio gap above 30 ms, and keyboard and mouse still present. |
| `pi5.hdmi_50hz` | `NOT RUN` on a Pi 3B+; requires a Pi 5 board and Pi 5 build. |
| `pi5.usb_sd_audio_cores` | `NOT RUN` on a Pi 3B+; requires a Pi 5 board and Pi 5 build. |

`pi3b.soak_30min` takes 30 minutes and needs a USB keyboard and mouse. The USB
and audio proofs need a keyboard, a mouse and an HDMI display that reports audio
support. Follow the prompts on HDMI or the serial console.

A `NOT RUN` result is not a pass. The suite stays `INCOMPLETE` until every
proof hook is implemented and passes on the board.

## What you need

- Raspberry Pi 3B+ with a 50 Hz capable HDMI display that supports audio.
- USB keyboard and USB mouse.
- USB serial cable connected to the Pi UART, 115200 baud, 8N1 (recommended).
- FAT32 SD card with the Pi 3B+ firmware files (`bootcode.bin`, `start.elf`,
  `fixup.dat`).
- Circle 51.x source built for AArch64 with multi-core enabled. The backend
  needs `libcircle.a`, the USB, input, filesystem, sound and scheduler
  libraries, and the SD card and FatFs add-ons.
- An AArch64 bare-metal toolchain. The default prefix is `aarch64-none-elf-`.
  Set `PREFIX64` if your toolchain uses another prefix.

## Build Circle

In the Circle source folder, configure for Pi 3 AArch64 with multi-core
support, then build the base libraries and the SD card and FatFs add-ons:

```sh
./configure -r 3 -p aarch64-none-elf- --keymap UK --multicore
./makeall
make -C addon/SDCard
make -C addon/fatfs
```

Check that `Config.mk` contains `ARM_ALLOW_MULTI_CORE`. The build script also
checks this and exits with an error if the library set is incomplete.

## Build the image

From the repository root:

```sh
make pi-phase0 CIRCLEDIR=/path/to/circle
```

Or run the script directly:

```sh
tools/build_pi_phase0.sh /path/to/circle
```

The script stages the build in `build/pi-phase0-pi3` and writes
`build/pi-phase0-pi3/kernel8.img`. Given a Circle tree built by
`tools/build_circle.sh qemu`, it builds the QEMU image in
`build/pi-phase0-qemu` instead. That image reports as `qemu-raspi3b`, runs the
boot, SD/FAT and cores checks, and reports the HDMI, audio, hot-plug, soak and
throughput checks as `NOT RUN`. Set `PREFIX64=...` if needed, for example:

```sh
PREFIX64=aarch64-none-elf- tools/build_pi_phase0.sh /path/to/circle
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
line. Example:

```text
phase0 Pi runner starting
report file: PH0PI.TXT
{"suite":"phase0","id":"phase0.cpu.65c12_klaus_functional",...}
...
{"suite":"phase0","id":"phase0.platform.pi3b.boot","target":"pi3b","status":"PASS",...}
...
summary suite=phase0 target=pi3b total=21 pass=... fail=0 not_run=0 error=0 status=PASS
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
