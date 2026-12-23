# AHAL: the Acorn hardware abstraction layer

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
