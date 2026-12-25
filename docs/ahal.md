# AHAL: the Acorn hardware abstraction layer

Status: design, not built. Nothing in the emulator or the tools implements AHAL yet.

AHAL decides, for every piece of machine hardware, whether the emulator
supplies it or a physical device does, and records why. It is software inside
the emulator on the Pi. It is not a protocol layer on the USB link: the link
carries management messages between AHAL and the controllers on the other
side (section 11), and nothing else of AHAL's.

Companion documents: [hardware design notes](hardware-design-notes.md) for the
boards, and the [input bridge protocol](input-bridge-protocol.md) for the USB
device that carries the management messages. Marks in this document: **V**
verified in a primary source or source code, **S** from a secondary source,
**U** unverified. Unmarked statements are design.

## 1. Scope and terms

Today the emulator models the BBC Model B, B+ and Master 128. The Electron is
being added, with the Plus 1, Plus 3, AP5, Slogger Master RAM Board and the
Open Source Turbo Card (OSTC). The Atom and Master Compact follow. The model
below covers them so the first implementation does not need reshaping, but
only the BBC family can be run against it until the Electron lands.

| Term | Meaning |
| --- | --- |
| Resource | A thing the machine has or can have: a sideways slot, an address range, a user port, the analogue port |
| Provider | Something that can supply a resource: a virtual implementation, or a physical device behind a controller |
| Controller | A device on the management link that exposes physical providers: the input bridge, an expansion bridge |
| Device | One physical unit with a stable identity: a controller, or a board behind one |
| Claim | A provider's request to supply a resource |
| Owner | The provider whose claim the resolver accepted |
| Ownership unit | The smallest thing that can have one owner: a slot, an address range, or a 6522 |

## 2. Model

### Resources

A resource has an identifier, a kind, an optional address window, and flags.
Identifiers are strings of the form `kind.index`, stable across runs and
configuration files.

| Kind | Identifier | Meaning |
| --- | --- | --- |
| `slot` | `slot.0` to `slot.15` | A 16 KB paged window at &8000; content is ROM or RAM |
| `range` | `range.fcb0` | A decoded block of 1 MHz bus or SHEILA addresses, named by base |
| `bus` | `bus.fred`, `bus.jim` | The 1 MHz bus pages &FC and &FD |
| `via` | `via.0`, `via.1` | A 6522 register block: the ownership unit for its ports |
| `userport` | `userport.0`, `userport.1` | A user-port connector on a VIA, with its address |
| `printer` | `printer.0` | Parallel printer port |
| `serial` | `serial.0` | Serial (RS423 on the BBC) |
| `analogue` | `analogue.0` | Analogue (joystick) port and ADC |
| `tube` | `tube.0` | Tube interface |
| `disc` | `disc.0` to `disc.3` | Drive slots on a disc controller |
| `keyboard` | `keyboard.0` | The machine keyboard |
| `mouse` | `mouse.0` | A pointing device on a user port |
| `audio` | `audio.out` | Sound output |
| `video` | `video.out` | The picture output: HDMI, 15 kHz RGB or composite |
| `gpio` | `gpio.0` to `gpio.27` | One pin of the Pi's 40-way header |

Flags: `internal` (part of the base machine: CPU, main RAM, the system ROM,
the chips on the board) or `expansion`. Internal resources are always supplied
by the virtual provider unless a configuration entry says otherwise.

A resource attribute set depends on its kind. A `slot` has `writable`
(sideways RAM) and the content source; a `via` has `base`; a `userport` has
`via`, `side` (`b` or `a`) and the `lines` it carries.

### Providers

A provider has an identifier, a class and a set of resources it can supply.

| Class | Meaning |
| --- | --- |
| `virtual` | An implementation inside the emulator: a ROM image in a slot, a virtual AMX mouse, the SD card on a user port |
| `imported` | Content read from physical hardware and held in emulator memory; it does not take part in bus cycles |
| `bridged` | A controller's local logic answers supported transactions for a real peripheral |
| `passthrough` | Physical hardware takes part directly in the electrical bus |
| `input` | A physical input device forwarded by a controller: the keyboard matrix, Bluetooth keyboards, mice and gamepads |
| `audio_out` | A physical sound output reached through a controller: Bluetooth audio |

All but `virtual` are physical classes. Only `bridged` and `passthrough` are
live; they are the subject of section 13. `input` and `audio_out` never take
part in bus cycles. For precedence in section 5 they rank below `imported`.

Identifiers: a virtual provider is `virtual:<name>` (`virtual:amx`,
`virtual:rom-image`). A physical provider is `<device-id>/<local-name>`.

### Device identity

A device identifier is four 16-bit fields.

| Field | Meaning |
| --- | --- |
| vendor | USB-style vendor ID; `0xFFFF` for a device the user declared by hand |
| product | Product ID within the vendor |
| revision | Hardware revision |
| instance | Distinguishes boards of the same product; the CRC-16 of the board's 64-bit unique ID, or a user-chosen number for hand-declared devices |

The text form is `vvvv:pppp:rrrr:iiii` in lower-case hex. The full 64-bit
unique ID is carried separately and disambiguates an instance collision. A
legacy board with no identification facility is declared by the user under
vendor `0xFFFF` and is never reported as identified (section 10).

### Capabilities

A device lists capabilities as 16-bit codes. Each carries a provenance:
established (the device or its contents said so), inferred (derived from
observed behaviour), or user-configured. The resolver and the menu show the
provenance. The codes are in section 11.

## 3. Resource catalogue

The addresses below are the stock ones. A provider may place a resource
elsewhere only where the catalogue says so. Machine types: **B** is the Model
B, **B+**, **M128** the Master 128, **Elk** the Electron (in progress). Later:
**Atom**, **MC** the Master Compact.

### Sideways slots

| Machine | Slots | Notes |
| --- | --- | --- |
| B | 0 to 15 | Four on the board; the rest through expansion. Select at &FE30 |
| B+ | 0 to 15 | Select at &FE30 |
| M128 | 0 to 15 | Four sockets, four sideways RAM banks as stock; select at &FE30 |
| Elk | 0 to 15 | Page register at &FE05. Plus 1 cartridge slot numbering is U |
| Atom (later) | none | The Atom has no paged ROM mechanism |

The repository's `slotNN` keys in `config/acorn.ini` name the virtual content
of a slot. A slot's content provider is one of: a ROM image, sideways RAM, a
banked EEPROM or I/O-banked ROM (not a static 16 KB image). Each slot is an
ownership unit.

### I/O and bus resources

| Resource | B | B+ | M128 | Elk |
| --- | --- | --- | --- | --- |
| `via.0` System VIA | &FE40 | &FE40 | &FE40 | none |
| `via.1` User VIA | &FE60 | &FE60 | &FE60 | none on the base machine |
| `via.ap5` expansion VIA | none | none | none | &FCB0 with an AP5 or user-port board (S) |
| `bus.fred` | &FC00 | &FC00 | &FC00 | &FC00 |
| `bus.jim` | &FD00 | &FD00 | &FD00 | &FD00 |
| `tube.0` | &FEE0 | &FEE0 | &FEE0 | &FCE0 with an AP5 (S) |
| `analogue.0` | &FEC0 | &FEC0 | &FEC0 | &FC70 (Plus 1) |
| `printer.0` | User VIA port A | User VIA port A | User VIA port A | &FC71 (Plus 1) |
| `serial.0` | &FE08 | &FE08 | &FE08 | &FC60 (S) |
| disc controller | &FE80 (8271) | &FE84 (1770) | &FE28 (1770) | &FCC0 (S) |

The BBC addresses are from the Service Manual memory map; the BBC printer data
port is the User VIA's port A (U: check against the Service Manual before the
printer resource is built). The Electron rows come from the Stardot memory map
threads (S): ADC chip select &FC70, parallel printer data &FC71, status &FC72,
page scrolling register &FC73, Econet &FC28, ACIA &FC60, floppy &FCC0, JIM
paged RAM &FD00 to &FDFF. Acorn's user guide gives the printer base as &FC70;
which one a ROM expects is a property of that ROM.

### User ports

A user port is an addressed instance, not a global singleton.

| Instance | Machine | VIA address | Lines |
| --- | --- | --- | --- |
| `userport.0` | B, B+, M128 | &FE60 (V) | Port B, CB1, CB2 |
| `userport.0` | Elk with an AP5 | &FCB0 (S) | Port B, CB1, CB2, one VIA |
| `userport.1` | Elk, AP5 redesign (2014) | &FCB0 (S) | Port A and CA1, CA2 side of the same VIA; pin allocation U |
| `userport.n` | Any | A second virtual VIA | Emulated only; address chosen by configuration |

Facts that govern the model:

- The original AP5 has one 6522 decoded in &FCB0 to &FCBF and one user-port
  socket. The 2014 redesign adds a second socket for the same VIA. So two
  AP5 ports are the two sides of one 6522, not two VIAs (S: Stardot thread on
  the AP5, 2014 to 2015).
- MartinB's Electron User Port board is a full 6522 at &FCB0 with two ports,
  identical to the Beeb (S).
- MMFS builds ask for a given VIA address: "U" &FE60 (BBC, Master) or &FCB0
  (Electron), "U2" &FE80, "U3" &FEA0 (V, MMFS wiki). A virtual second user
  port therefore sits on a second VIA at one of those addresses, and on the
  BBC it must not collide with the disc controller at &FE80.
- AMX needs the VIA address its ROM was built for. The BBC ROM tests &FE6x; the
  Electron build looks at &FCxx (S).
- MMFS and AMX both use PB0, CB1 and CB2. They cannot share a user port.

Ownership unit. The VIA owns its register block. IFR, IER, ACR, PCR, the
timers and the IRQ output are shared by both ports of a VIA. A physical AP5
cannot give one port to a virtual device and keep the other physical, unless
a controller routes individual registers (data registers virtual or physical
per side) and nothing needs the shared registers on the side it does not own.
No hardware specified in this repository does that. Section 5 states what the
resolver does with `userport` claims on a shared VIA.

Owner types for a port. `mouse` (virtual AMX), `mmfs` (virtual SD card),
`physical` (a real device on a real port), `none`.

### Other resources

`keyboard.0` has providers `usb` (any HID keyboard, including the bridge's
boot-protocol interface), `bridge` (the bridge's matrix report) and
`bluetooth` (a source forwarded by the bridge). `mouse.0` has providers `usb`
and `bluetooth`, both feeding a virtual AMX backend on a user port. `audio.out`
has providers `hdmi` and `bluetooth` (A2DP through the bridge).

Keyboard sources are not exclusive. Every enabled keyboard provider feeds one
key state: a key is down while any source holds it, and each source keeps its
own held keys, so a release from one source never lifts a key held by another.
A bridge whose matrix path is bound has its own boot-protocol interface turned
off, because both report the same physical keys. A USB keyboard beside a bridge
is therefore a second source, not a conflict. Two bridges are two devices with
different unique IDs: each is a source, every bridge whose profile matches
receives the LED state, and a Bluetooth source or audio sink belongs to the
bridge that paired it. Resources that cannot be shared (`audio.out`, `video.out`, a user
port, a slot, a GPIO pin) have one owner, chosen as in section 5.

### Video output

`video.out` has providers `hdmi` and `dpi`, and on the Pi 3B+ and Pi 4
`composite`. HDMI is the default. `dpi` is the 15 kHz RGB output of the
Acorn machines: the GPU drives the Pi's parallel RGB interface from
`config.txt`, which also switches the pins, and Board C turns it into the DIN-6 TTL or analogue SCART
signals a monitor expects (hardware design notes, section 8). `composite` is
the 3.5 mm AV jack; on the Pi 4 it is available only with `enable_tvout=1`,
which turns HDMI off. The video choice is read when the kernel starts, because
the firmware configures the output before the kernel runs; changing it needs a
reset. The timing follows the machine: 50 Hz and 312 lines for the Electron
and the BBC family, about 60 Hz and 262 lines for the Atom (U).

The `dpi` provider needs pins, so it claims them as `gpio` resources below.
The Pi 5, Pi 500 and Pi 500+ route DPI through the RP1 chip and Circle has no
driver, so `dpi` is not offered there.

### The GPIO header

The Pi's header is a shared resource. Each pin `gpio.N` has one owner from this
set: `dpi` (the video interface), `bus` (a live-bus provider on Board B),
`serial` (a console UART), `board` (a pin that a board or HAT fixes in
hardware) or `free`. A provider that needs pins declares the set when it
declares its capabilities.

| Owner | Pins | Notes |
| --- | --- | --- |
| `dpi`, RGB565, format 2 | `gpio.0` to `gpio.19` | Leaves 20 to 27 |
| `dpi`, RGB565, formats 3 and 4 | `gpio.0` to `gpio.24`, `gpio.0` to `gpio.25` | |
| `dpi`, RGB666, format 5 | `gpio.0` to `gpio.21` | Leaves 22 to 27 |
| `dpi`, RGB666, format 6 | `gpio.0` to `gpio.25` | Leaves 26, 27 |
| `dpi`, RGB888, format 7 | `gpio.0` to `gpio.27` | Leaves none |
| `serial` | `gpio.14`, `gpio.15` | The console UART; these are also DPI data pins in RGB565 and wider |
| `bus` | Declared by the provider | A Tube or 1 MHz bus engine uses most of the header |

The clash rule: a pin has one owner. DPI claims the pins `config.txt` switches
to the DPI function. With the stock overlays that is the whole group of the
format, wired or not. A `gpio=` list can switch only the wired pins, and then
`dpi` claims only those (U: whether the display works that way). A live-bus
provider that needs any pin in the group, or the serial console, is refused
while `dpi` owns the group, and the refusal names the pin and the owner. Under
RGB565, GPIO 20 to 27 remain for a provider that fits in eight pins. A
provider that needs more than that, such as a full 1 MHz bus interface, and
`dpi` cannot both be bound on one Pi: the resolver picks the one the user
configured, or the more live provider, and records the other as a
conflict. The check is the Pin row of the conflict checks in section 5.

Diagnostics never use the header. With no serial lead, the emulator writes
diagnostics to a file on the SD card and to the screen, so the serial owner is
rarely used.

On the Pi 5, Pi 500 and Pi 500+ the header is driven through the RP1 chip.
Which pins can be driven in real time from a bare-metal kernel there is U, and
`bus` providers are not offered on those boards until it is known.

## 4. Provider kinds, concretely

| Provider | Class | Supplies | Needs |
| --- | --- | --- | --- |
| ROM image file | virtual | `slot.N` content | An image on the card |
| Sideways RAM | virtual | `slot.N` writable | None |
| Virtual AMX | virtual | `mouse.0` on a `userport.N` | A VIA at the ROM's expected address |
| Virtual MMFS SD | virtual | The SD card interface on a `userport.N` | A VIA at the build's address |
| Imported cartridge ROM | imported | `slot.N` content | A controller that can read the ROM safely |
| Physical cartridge ROM | passthrough | `slot.N` live | Board B and a live-bus design |
| Physical Plus 1 or AP5 peripherals | bridged or passthrough | `analogue.0`, `printer.0`, `via.ap5` | Board B |
| Electron expansions: Plus 1, Plus 3, AP5, Slogger Master RAM Board, OSTC | virtual | Their resources on the Electron (U: addresses and registers are catalogued when each is built) | None |
| HDMI | virtual | `video.out` | Nothing |
| DPI 15 kHz RGB | virtual | `video.out` | Board C and the DPI pins |
| Composite | virtual | `video.out` | A Pi 3B+ or Pi 4 |
| Bridge keyboard | input | `keyboard.0` | Board A |
| Bluetooth sources | input | `keyboard.0`, `mouse.0`, `analogue.0` | Board A on a Pico 2 W |
| Bluetooth audio | audio_out | `audio.out` | Board A on a Pico 2 W |

Input providers on Board A are physical for precedence but never take part in
bus cycles; they feed emulator-side input handlers. Only Board B providers
fall under section 13.

## 5. Resolver

### Modes

| Mode | Behaviour |
| --- | --- |
| `emulated` | Physical providers are ignored unless a per-resource `source = physical` asks for one |
| `hybrid` | Default. A claimable physical provider wins; otherwise the selected or default virtual provider; otherwise the resource is absent |
| `hardware_first` | As hybrid, but a physical provider that is present and cannot be claimed leaves the resource unbound with a reported conflict; the resolver never emulates over hardware that is there |
| `hardware_only` | Expansion resources are bound only to physical providers; no virtual replacement is created for missing hardware. Internal resources stay virtual |

Per-device and per-resource overrides apply in every mode. Specificity
decides: a resource entry beats a device entry beats the global mode.

### Inputs

For each run the resolver takes:

1. The machine's resource list.
2. The provider set: virtual providers that are enabled and compatible, and
   physical providers whose device is in state `detected` or better, enabled,
   not isolated, and compatible with the machine.
3. Configuration: mode, overrides, port owners, `expects` addresses.
4. User priorities set per provider.

### Claimability

A physical provider is claimable for resource r when its device is present,
enabled by the user (section 12), not in a fault state, its capability set
includes r's kind, and no conflict check below fails.

### Procedure

Resources are processed in a fixed order: internal before expansion;
`via` before `userport` before `mouse`; then by kind, then by identifier. The
same inputs always give the same result.

For each resource r:

1. Collect the candidate providers that can supply r.
2. Take the effective policy for r from the most specific override.
   `source` is one of `auto`, `physical`, `virtual`, `none` or a provider
   identifier.
3. Order the candidates:
   - `none`: no candidate; r is absent.
   - A provider identifier: that provider only.
   - `physical`: physical candidates only. `virtual`: virtual only.
   - `auto`: per the mode, physical first (hybrid, hardware first), virtual
     only (emulated), or physical only for expansion (hardware only).
4. Within the physical class the order is: higher user priority; then the more
   live class (`passthrough`, `bridged`, `imported`, `input`, `audio_out`); then provenance
   (identified before inferred before user-declared); then the lower device
   identifier. Within the virtual class: a selected provider, then the default.
5. For each candidate in order, run the conflict checks. The first candidate
   that passes becomes the owner. A candidate that fails is recorded with the
   reason and the next is tried, except under `hardware_first` for a present
   physical provider and under an explicit `source`.
6. Record the decision (below), and mark r bound or absent.

### Conflict checks

| Check | Fails when |
| --- | --- |
| Slot | The slot already has an owner |
| Range | The address range overlaps one with a different owner |
| VIA | The VIA is owned by a provider that is not the claimant's, and the claim is for a different port of that VIA, and the VIA owner cannot split (section 3) |
| Line | Two devices on one port need the same line (MMFS and AMX on PB0, CB1, CB2) |
| Address | A ROM's `expects` address differs from the user port's VIA address |
| Reserved | The range is blocked: the VIA, Tube and Plus 1 ranges must not be decoded by the 1 MHz bus buffer (S) |
| Pin | A claimed `gpio` pin already has another owner (section 3) |
| Safety | The provider is isolated or in fault |

The address check uses the ROM's known address (from a ROM database keyed by
CRC-32) or the `expects` key. A mismatch is reported with both addresses and
the claim is refused. AHAL does not patch ROMs.

### User-port assignment

Each user port is assigned in configuration to one owner type. The mouse owner
runs the virtual AMX on that port's VIA. When a physical provider also
reports a port at that VIA, the virtual owner wins that port and the physical
side is marked unavailable for it, with the reason shown. A second port that
is on a different VIA stays with whoever the resolver gave it to.

On a shared VIA, which is the real AP5 case, the VIA is the ownership unit.
If the physical provider declares the capability `via.split` (section 11), the
resolver gives the virtual owner one port's data and direction registers and
the physical provider the other's, and the VIA's shared registers go to the
virtual owner. Without that capability the claim for the second port fails the
VIA check and the other port is shown as unavailable because its VIA is taken.
No specified hardware declares `via.split`.

### Decision record

Each resource keeps one record.

| Field | Content |
| --- | --- |
| resource | Identifier |
| owner | Provider identifier or none |
| rule | `forced`, `physical-preferred`, `virtual-selected`, `virtual-default`, `fallback-no-physical`, `fallback-conflict`, `absent-policy`, `hardware-only`, `unbound-conflict` |
| considered | List of candidates, each with a rejection reason or accepted |
| inputs | Mode, effective policy, device states and provenance at the time |

The menu and the log are views of these records (section 9).

## 6. When resolution runs

The resolver runs at:

- Configuration load.
- Reset (power-on and BREAK).
- Safe hot-plug points: while the F11 menu has the machine paused, and at the
  next field boundary for a removal.

It never runs per bus access, per instruction or inside a field. The emulator
holds 50 Hz; resolution cost is paid at points where the machine is stopped or
where the cost is amortised over one field.

### Classes of change

| Class | Examples | When it applies |
| --- | --- | --- |
| Immediate | Mouse scale, audio output, keyboard source (USB, bridge, Bluetooth), LED mapping | At the next safe point; no reset |
| At reset | ROM or RAM in a slot, any change to the memory map, user-port owner, enabling or disabling a physical provider on a bus, mode | After the next reset; the menu offers "Apply and reset" |
| Refused | A claim that fails a conflict check; enabling a provider that is isolated and has no user confirmation; a change while a live device transaction is open | Reported with the reason; nothing changes |

Changes affecting ROM or the memory map apply at reset because software has
already read ROM and probed hardware. Changing them under a running machine
would give it a memory map it has not seen.

Hot-plug:

- An arriving device is added to the inventory and shown. It is not claimed.
  If the policy would give it a resource it is shown as pending until reset.
- A device removed while live is isolated at once by the controller; the
  resource enters state `lost`, reads return the machine's open-bus value, and
  the menu shows that a reset is needed. It does not fall back to virtual until
  reset.
- A removed input device (keyboard, mouse) falls back at the next field
  boundary to the next provider in order.

## 7. The fast path

After resolution every bound resource has either direct handlers or a pointer.
The emulator installs them in its dispatch structures for the resource's
address range, one handler pair per address, in the style of Pi1MHz's
one-callback-per-address registration (V). A slot maps to a 16 KB window
pointer. After that the access path does not consult AHAL.

An `imported` ROM is memory, mapped like any virtual ROM. A `bridged` or
`passthrough` provider has no handler in the emulator's dispatch: its
addresses are served on the GPIO side (section 13), and the emulator
dispatch marks them as external so accesses from the emulated CPU are
forwarded or elided according to the live-bus design.

Re-resolution replaces handlers. Nothing is changed while a field runs.

## 8. Configuration

Keys live in `config/acorn.ini`. The names are illustrative but concrete: the
parser follows the existing section and key style. The virtual content of a
slot still comes from the existing `slotNN` key of the machine section.

```ini
[hardware]
mode = hybrid            ; emulated | hybrid | hardware_first | hardware_only
discovery = on           ; look for controllers on USB
probe_legacy = off       ; allow probing that writes to legacy hardware

[hardware.slot.13]
source = physical        ; auto | physical | virtual | none | <provider id>

[hardware.slot.12]
source = virtual

[hardware.userport.0]
owner = mouse            ; none | mouse | mmfs | physical | auto
expects = FCB0           ; optional VIA address the ROM needs

[hardware.userport.1]
owner = physical

[hardware.device.1209:0001:0001:3f2a]
enabled = on             ; physical providers start disabled
priority = 10

[video]
output = hdmi            ; hdmi | dpi | composite; read at start-up
dpi_format = 2          ; dpi_output_format value, 2 to 7; sets the pins DPI claims

[hardware.gpio]
bus_pins =               ; pins a live-bus provider claims, comma separated

[input]
mouse = usb              ; usb | bluetooth | none
mouse_impl = amx
audio_out = hdmi         ; hdmi | bluetooth
audio_bt_device = 00:11:22:33:44:55
```

`enabled` is written only by the menu or by editing the file; an update
message from a device cannot set it.

## 9. Menu and log

The F11 menu gains a "Hardware" page. One row per resource that is bound,
absent, in conflict or pending:

| Column | Content |
| --- | --- |
| Resource | `slot.13`, `userport.0` |
| Owner | `virtual:amx`, `1209:0001:0001:3f2a/cart0` |
| State | `bound`, `absent`, `conflict`, `pending`, `lost` |
| Why | The rule in plain words |

A row opens to the decision record: every candidate considered and why each
lost. The device list shows each device with its state and the provenance of
its capabilities. Mode and overrides are editable; changes follow the classes
in section 6, and the page marks the rows that need a reset.

The log gets one line per decision:

```text
ahal: slot.13 -> 1209:0001:0001:3f2a/cart0 (imported) [physical-preferred]
ahal: slot.12 -> virtual:rom-image (SWRAM) [virtual-selected]
ahal: userport.0 -> virtual:amx [forced]; physical via.ap5 side unavailable
ahal: userport.0 mmfs refused: via at FE60 owned by virtual:amx [conflict:line PB0 CB1 CB2]
ahal: userport.0 amx refused: ROM expects FE60, port is at FCB0 [conflict:address]
```

## 10. Discovery truthfulness

A device is in exactly one of four states.

| State | Meaning |
| --- | --- |
| `absent` | Nothing seen |
| `detected` | Electrical presence or activity observed; no identity |
| `identified` | Identity established by the device's own descriptor, or by reading its contents and recognising them (a ROM matched by CRC-32) |
| `inferred` | A likely type derived from observed behaviour or from user configuration |

Rules:

- The resolver and the menu never show `inferred` as `identified`. A state moves
  to `identified` only on an identity source: a descriptor, an ID EEPROM, a
  content match.
- Probing that writes to legacy hardware can only produce `inferred`. Example:
  writing and reading back the data direction register at &FCB0 shows a
  register file that behaves like a 6522; it does not show an AP5. Probing is
  off by default (`probe_legacy`), is opt-in per probe, and needs a user
  action.
- Each capability has its own provenance: established, inferred or
  user-configured. A hand-declared device has only user-configured
  capabilities.
- A device reports separately: presence, identity, capabilities with
  provenance, current bus ownership, and whether it is safe to enable.

Discovery levels by hardware:

| Level | Hardware | Identification |
| --- | --- | --- |
| A | New boards designed for this project | An ID EEPROM or controller descriptor: identity, firmware version, machine families, devices, slots, memory resources. State `identified` |
| B | Legacy hardware a controller can read | Read the ROM or cartridge, transfer it, match by CRC-32. `identified` on a match, otherwise `detected` |
| C | Legacy hardware with no identification (Plus 1, AP5, third-party boards) | `detected` by activity; `inferred` by user configuration or an opt-in probe |

## 11. Management protocol

The AHAL side of the emulator talks to controllers over a framed message
channel. On the input bridge the channel is carried on the vendor-specific
USB interface, alongside the input reports (see the
[input bridge protocol](input-bridge-protocol.md), section 3, for endpoints
and transport). A controller on a different transport reuses the same frames.

### Frame

One frame is one USB packet, at most 64 bytes. All integers are
little-endian.

| Offset | Size | Field | Meaning |
| --- | --- | --- | --- |
| 0 | 1 | version | Protocol major version; 1 here |
| 1 | 1 | type | Message type |
| 2 | 1 | flags | See below |
| 3 | 1 | reserved | 0; ignored on receipt |
| 4 | 2 | tag | Request identifier chosen by the sender; a response echoes it; events use 0 |
| 6 | 2 | length | Payload length in bytes, at most 56 |
| 8 | length | payload | Fixed layout for types 0x01 to 0x1F; TLV fields for 0x20 and up |

Flags: bit 0 `RESPONSE`, bit 1 `ERROR` (a response that failed; the payload is
an error TLV set), bit 2 `EVENT` (unsolicited). Other bits are 0.

A TLV is one byte of type, one byte of length, then the value. Types with bit
7 set are critical.

### Versioning and unknown fields

- `HELLO` carries the host's version range; the controller answers with the
  highest version both support, or an `UNSUPPORTED_VERSION` error carrying its
  own range. Minor changes add TLV types and message types and keep the
  version byte.
- An unknown non-critical TLV is skipped using its length. An unknown critical
  TLV makes the receiver reject the message with `UNKNOWN_CRITICAL_FIELD`.
- An unknown request type gets `UNKNOWN_TYPE`; an unknown event is ignored.
- A length that does not fit the frame, or a TLV that runs past the payload,
  gets `BAD_LENGTH`.

### TLV types

| Type | Name | Value |
| --- | --- | --- |
| 0x01 | `error_code` | u16 |
| 0x02 | `error_text` | UTF-8, at most 40 bytes |
| 0x03 | `error_type` | u8, the request type that failed |
| 0x10 | `device_id` | 4 x u16: vendor, product, revision, instance |
| 0x11 | `unique_id` | 8 bytes, the board's unique ID |
| 0x12 | `device_kind` | u8: 1 input bridge, 2 expansion bridge, 3 board behind a controller, 4 hand-declared |
| 0x13 | `state` | u8: 0 absent, 1 detected, 2 identified, 3 inferred |
| 0x14 | `name` | UTF-8, at most 32 bytes |
| 0x15 | `firmware` | u8 major, u8 minor, u16 patch |
| 0x17 | `version_range` | u8 minimum, u8 maximum |
| 0x18 | `max_frame` | u16, 64 |
| 0x19 | `list_kind` | u8: 1 capabilities, 2 resources, 3 providers |
| 0x20 | `resource` | u8 kind, u8 index, u16 base, u16 size, u8 flags |
| 0x21 | `provider_class` | u8: 1 imported, 2 bridged, 3 passthrough, 4 input, 5 audio out |
| 0x22 | `provider_name` | UTF-8, at most 16 bytes |
| 0x30 | `capability` | u16 code, u8 provenance (0 established, 1 inferred, 2 user-configured) |
| 0x31 | `isolation` | u8: 0 isolated, 1 enabled |
| 0x32 | `nonce` | u32 |
| 0x33 | `priority` | u8 |
| 0x34 | `user_action` | u8 bit 0 confirmed in the host UI |
| 0x35 | `live_mode` | u8: 1 imported, 2 bridged, 3 passthrough |
| 0x36 | `probe_kind` | u8: 1 read-only presence, 2 write test |
| 0x40 | `offset` | u32 |
| 0x41 | `length` | u32 |
| 0x42 | `crc32` | u32, IEEE 802.3 |
| 0x43 | `data` | bytes |
| 0x44 | `crc16` | u16, CRC-16/CCITT-FALSE |
| 0x50 | `bus_state` | u8: 0 isolated, 1 monitoring, 2 active, 3 fault |
| 0x51 | `bus_faults` | u16 bit set; bit 0 contention, bit 1 over-current, bit 2 watchdog, bit 3 unsafe state |
| 0x60 | `more` | u8, 1 when the list continues |
| 0x61 | `cursor` | u16 index of the first entry wanted |
| 0x62 | `generation` | u16, increments on every inventory change |

Resource kind codes in `resource`: 1 slot, 2 range, 3 bus, 4 via, 5 userport,
6 printer, 7 serial, 8 analogue, 9 tube, 10 disc, 11 keyboard, 12 mouse, 13
audio. Flag bits: 0 writable, 1 live, 2 imported.

Capability codes:

| Code | Name | Meaning |
| --- | --- | --- |
| 0x0001 | `rom.read` | Can read ROM contents for import |
| 0x0002 | `live.bridged` | Can serve a peripheral through local logic |
| 0x0003 | `live.passthrough` | Can take part in the bus |
| 0x0004 | `via.split` | Can route the two ports of one VIA to different owners |
| 0x0005 | `hotplug` | Reports arrival and removal |
| 0x0006 | `ident.eeprom` | Identifies itself from an EEPROM |
| 0x0007 | `probe.legacy` | Can run a probe that writes to legacy hardware |
| 0x0008 | `isolation.button` | Needs a local button to leave isolation |
| 0x0010 | `input.matrix` | Reports keyboard matrix state |
| 0x0011 | `input.bt_host` | Hosts Bluetooth input devices |
| 0x0012 | `audio.a2dp_source` | Streams audio to Bluetooth sinks |

### Message types

Requests are sent by the host. Responses echo the type and tag with the
`RESPONSE` flag. Events are sent by the controller.

| Type | Name | Request payload | Response payload |
| --- | --- | --- | --- |
| 0x20 | `HELLO` | `version_range`, `max_frame` | `version_range` with minimum and maximum both set to the chosen version, `device_id`, `unique_id`, `device_kind`, `firmware`, `max_frame`, up to three `capability`, `more` |
| 0x21 | `KEEPALIVE` | none | none; see below |
| 0x30 | `DISCOVER` | none | none; starts a scan, results arrive as events and in the list |
| 0x31 | `GET_DEVICE_LIST` | optional `cursor` | `generation`, up to three `device_id` and `state` pairs, `more` |
| 0x32 | `GET_DEVICE_INFO` | `device_id`, optional `list_kind`, optional `cursor` | Without `list_kind`: `name`, `state`, `device_kind`, `isolation`, `nonce`. With it: one list, as many entries as fit (5 `capability`, 5 `resource`, or 2 `provider_class` and `provider_name` pairs per frame), and `more` |
| 0x33 | `READ_DEVICE_STATUS` | `device_id` | `state`, `isolation`, `bus_state`, `bus_faults` |
| 0x34 | `READ_ROM` | `device_id`, `resource`, `offset`, `length` | `offset`, `length`, `crc32` over the range, sent after the last `ROM_DATA` |
| 0x35 | `ENABLE_DEVICE` | `device_id`, `nonce`, `user_action`, `live_mode` | `isolation`, new `nonce` |
| 0x36 | `DISABLE_DEVICE` | `device_id` | `isolation` |
| 0x37 | `SET_PRIORITY` | `device_id`, `priority` | `priority` |
| 0x38 | `GET_BUS_STATUS` | none | `bus_state`, `bus_faults`, `generation` |
| 0x39 | `PROBE` | `device_id`, `probe_kind`, `user_action` | `state` (`inferred` at best), `capability` list with provenance `inferred` |
| 0x40 | `DEVICE_ADDED` | event | `device_id`, `state`, `generation` |
| 0x41 | `DEVICE_REMOVED` | event | `device_id`, `generation` |
| 0x42 | `DEVICE_CHANGED` | event | `device_id`, `state`, `generation` |
| 0x43 | `BUS_FAULT` | event | `device_id`, `bus_state`, `bus_faults` |
| 0x44 | `ROM_DATA` | event | `offset`, `data` (32 bytes), `crc16` over the data |

Other types: 0x01 to 0x1F are fixed-layout input and output reports, 0x50 to
0x6F the Bluetooth and audio messages, and 0x70 to 0x7F diagnostics and
configuration. All three are in the input bridge protocol.

Lists. A response that carries a list fills at most the 56 payload bytes and
sets `more` to 1 when entries remain. The host repeats the request with
`cursor` set to the number of entries it already has. `generation` is returned
with each page; if it changes between pages the host starts the list again.

Keepalive. The host sends a frame to every attached controller at least once a
second, a `KEEPALIVE` when it has nothing else. The controller counts any host
frame as proof of life. After three seconds without one it isolates its
physical providers (section 12).

Errors, as `error_code`:

| Code | Name |
| --- | --- |
| 0x0001 | `UNSUPPORTED_VERSION` |
| 0x0002 | `UNKNOWN_TYPE` |
| 0x0003 | `UNKNOWN_CRITICAL_FIELD` |
| 0x0004 | `BAD_LENGTH` |
| 0x0005 | `BAD_FIELD` |
| 0x0006 | `BUSY` |
| 0x0010 | `NOT_CONFIRMED`: the nonce is stale or the user action is missing |
| 0x0011 | `NEEDS_LOCAL_CONFIRM`: the device needs its local button |
| 0x0012 | `ISOLATED` |
| 0x0013 | `NOT_SAFE` |
| 0x0020 | `NO_SUCH_DEVICE` |
| 0x0021 | `NO_SUCH_RESOURCE` |
| 0x0022 | `NOT_SUPPORTED` |
| 0x0030 | `ROM_READ_FAILED` |
| 0x0031 | `RANGE` |
| 0x0040 | `PROBE_NOT_ALLOWED` |
| 0x0041 | `PROBE_FAILED` |
| 0x00FF | `INTERNAL` |

### ROM read

`READ_ROM` names a resource, an offset and a length. The controller answers
with a response that has `more` set to 1 when it accepts, then streams
`ROM_DATA` events of 32 bytes, each with its offset and a CRC-16, and ends with
a second response, same tag, with `more` 0 that carries `offset`, `length` and
the CRC-32 of the whole range. A 16 KB slot is 512 chunks. The host checks
every chunk CRC and the final CRC-32, and re-requests any range that fails
(a gap in offsets counts as a failure). Only one read runs per device;
another `READ_ROM` gets `BUSY`. Input reports take priority over `ROM_DATA` on
the shared endpoint, so a ROM read does not delay the keyboard.

A read ends early on an `ERROR` response, on `DEVICE_REMOVED`, on a USB
disconnect, or when no `ROM_DATA` arrives for 500 ms. The host then discards
the partial data. It never maps a partly read image: the slot stays unbound
and the menu shows `ROM_READ_FAILED`. A read of the same range can be started
again after the device is back and has been through `HELLO`.

### Hot-plug

Controllers with `hotplug` send `DEVICE_ADDED`, `DEVICE_REMOVED` and
`DEVICE_CHANGED`. Events are not acknowledged. Every inventory change bumps
`generation`; the host compares it to its own and calls `GET_DEVICE_LIST` when
they differ, so a missed event costs a poll. Section 6 says what the resolver
does with each.

## 12. Safety rules

1. A physical provider that can drive a bus starts electrically isolated:
   bus transceivers high impedance or input, direction fixed to input, no
   strobes driven. It is isolated at power-up, after any hot-plug of a
   board, after a controller reset, after a USB reset, and after three
   seconds without any frame from the host.
2. Leaving isolation needs an explicit user action. The host sends
   `ENABLE_DEVICE` with the current `nonce` and `user_action`. The nonce
   changes whenever the device returns to isolation, so an enable always
   refers to the hardware the user just saw. It is a guard against stale
   state, not authentication. A controller with `isolation.button` also needs
   a local button press within 30 seconds, and refuses until then with
   `NEEDS_LOCAL_CONFIRM`.
3. The host confirms an enable in the F11 menu, once per device instance. The
   `enabled` key in `acorn.ini` records that confirmation. At start-up the host
   re-enables only a device whose identifier matches an enabled entry; a
   different board, or the same product with another instance number, stays
   isolated.
4. `DISABLE_DEVICE` is always accepted and isolates at once.
5. The resolver never enables a device. It only uses one that is enabled.
6. Controllers refuse an enable that would let two providers drive an
   overlapping range. The host performs the same check first; the controller's
   check is the one that counts.
7. A ROM read drives only the signals of a normal read cycle. A controller
   that cannot establish this for a given board refuses with `NOT_SAFE`.
8. A detected contention or over-current isolates the device and raises
   `BUS_FAULT`. The host does not re-enable it without a new user action.
9. A probe that writes to legacy hardware is never run unless `probe_legacy`
   is on and the user confirms that probe. Its result is `inferred`.
10. A hand-declared device starts isolated like any other.

## 13. Live bus participation

USB carries management and input only. The link has a 1 ms frame, host
scheduling and jitter that are three orders of magnitude slower than a 6502
cycle, and the Pi cannot answer a bus cycle through it. No message in section
11 is, or becomes, a bus cycle.

Live participation (the `bridged` and `passthrough` classes, Board B) takes
the Pi's own GPIO, driven from a dedicated core, through level shifters and a
CPLD that holds the address decode, data buffering, direction control and
bus timing. A Pico alongside carries discovery and the management link. This
is the arrangement PiTubeDirect uses for the Tube (S: README; its core and
timing details are U) and Pi1MHz uses for the 1 MHz bus (V: callbacks run in
the FIQ, one per address).

### What changes in the emulation loop

The emulator today runs each 20 ms field as a burst of about 10 ms and waits
out the rest (`docs/architecture.md`, field deadline 20 ms). Emulated time
runs ahead of real time inside the field. That is wrong for a live device,
which lives in real time. The loop has two scheduling modes.

| Mode | Used when | Behaviour |
| --- | --- | --- |
| Burst | No live provider is enabled | As today |
| Lockstep | Any live provider is enabled | The emulated CPU never runs more than a small slack ahead of real time; the loop runs in slices of at most the slack and waits for real time between them |

Passive live devices (ROM, SRAM, latches with no timing of their own) can
tolerate run-ahead: the emulated CPU's access to them is a request to the
GPIO core, which performs one physical cycle and returns. The CPU stalls for
the cycle. An active device (one with its own timers, interrupts or a
conversion in progress) requires lockstep, and a physical interrupt line is
delivered into the emulated CPU with the real time it occurred.

The scheduling mode is chosen by the resolver and changes at reset only. The
slack, the stall cost of an external cycle, and the headroom lockstep leaves
for video and sound are unmeasured (U) and need a prototype.

Pin count and board support are open. A full 6502 bus needs more signals than
the 40-pin header gives without multiplexing, so the CPLD multiplexes the bus
onto fewer GPIO. The Pi 5 and Pi 500 reach their header through the RP1 over
PCIe; whether a dedicated core can meet bus timing through it is unverified
(U). If it cannot, live participation is limited to the boards where it can,
and ROM import through a Pico remains available on all.

## 14. Worked examples

### A USB mouse as AMX on one AP5 port, the other port physical

An Electron with a redesigned AP5 (two sockets, one 6522 at &FCB0, section 3).
The user plugs a USB mouse and wants it as an AMX.

```ini
[hardware]
mode = hybrid

[hardware.userport.0]
owner = mouse
expects = FCB0

[hardware.userport.1]
owner = physical

[input]
mouse = usb
mouse_impl = amx
```

Resolution:

1. `via.ap5` is a resource at &FCB0. The AP5 reports it as `detected`; the
   user declared it, so provenance is user-configured. Isolated until enabled.
2. `userport.0` has owner `mouse`. The virtual AMX provider claims it. The
   AMX ROM's expected address, FCB0, equals the port's VIA address: the
   address check passes.
3. `userport.1` has owner `physical`. Its provider is the AP5 on the VIA that
   `userport.0` just claimed.
4. Case (a), the AP5's controller declares `via.split`: the virtual AMX gets
   port B's data and direction registers, the physical provider gets port A's,
   and the shared registers (ACR, PCR, IER, IFR, timers) go to the virtual
   owner. The physical side loses CA1, CA2 and any interrupt from port A.
   Both are bound.
5. Case (b), no `via.split` (every currently specified controller): the claim
   for `userport.1` fails the VIA check. `userport.0` is bound to the virtual
   AMX, `userport.1` is `conflict`, and the port's physical hardware is
   unreachable.

```text
ahal: userport.0 -> virtual:amx [forced]
ahal: userport.1 physical refused: via at FCB0 owned by virtual:amx, no via.split [conflict:via]
```

With the original AP5, which has one socket, only `userport.0` exists and
case (b) is the whole story: the mouse owns the port, and the physical VIA at
&FCB0 stays isolated until reset.

### MMFS and AMX on one BBC user port

A Model B has one user port, `userport.0` at &FE60. The config asks for both:

```ini
[hardware.userport.0]
owner = mmfs
[input]
mouse = usb
mouse_impl = amx
```

An MMFS "U" ROM and an AMX ROM both drive PB0, CB1 and CB2. The resolver
gives the port to its configured owner, `mmfs`, and the mouse finds no free
port.

```text
ahal: userport.0 -> virtual:mmfs-sd [forced]
ahal: mouse.0 unbound: no free user port; userport.0 lines PB0 CB1 CB2 in use by virtual:mmfs-sd [conflict:line]
```

The menu offers the two ways out: swap the owner to `mouse` (and run MMFS
another way), or add a second virtual user port at an address that passes the
range check and that an MMFS build exists for ("U2" &FE80 or "U3" &FEA0).
&FE80 is the disc controller on a Model B, so only an address free in that
machine's map is offered. Either change applies at reset.

### A physical cartridge ROM in slot 13, slot 12 virtual

An Electron with a Plus 1 and a controller on Board B that can read a
cartridge.

```ini
[hardware]
mode = hybrid

[hardware.slot.13]
source = physical

[hardware.slot.12]
source = virtual
```

Resolution:

1. The controller reports a cartridge in slot 13 with capability `rom.read`.
   The ROM matches a CRC-32 in the database, so its state is `identified`.
   (The Plus 1's cartridge slot numbering is U; the slot is whatever the
   controller reports.)
2. `slot.13` has a physical override. A controller with only `rom.read`
   offers an imported provider, so the image is read once and mapped as
   memory. A controller that also declares `live.passthrough` offers a live
   provider, which ranks higher; leaving isolation in that mode is a separate
   user confirmation (`live_mode` in `ENABLE_DEVICE`).
3. `slot.12` is forced virtual. It takes the ROM image from `slot12` in the
   machine section, or sideways RAM if none.
4. Both slots are set at reset. Enabling the cartridge device is a user action
   (section 12); until then the slot is `pending`.

```text
ahal: slot.13 -> 1209:0002:0001:41c7/cart0 (imported) [physical-preferred]
ahal: slot.12 -> virtual:rom-image [virtual-selected]
```

## 15. Unverified

- Electron keyboard polarity as the CPU sees it.
- The AP5 schematic, its IRQ routing and the second socket's pins.
- Plus 1 cartridge slot numbering.
- Electron AMX ROM line use.
- Whether the BBC printer data is User VIA port A.
- PiTubeDirect's core and timing; GPIO latency on the Pi 5 and Pi 500.
- Whether the firmware's legacy DPI parameters work under Circle on the Pi 4,
  and whether a `gpio=` list covering only the wired pins drives the display.
- The Atom's field rate on a UK machine.
- Registers and addresses of the Electron Plus 3, Slogger Master RAM Board and
  OSTC.
- Lockstep slack, stall cost and headroom.
- How B-Em, BeebEm and beebjit treat expansion hardware.
