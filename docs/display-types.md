# Display types

`display_type` in `acorn.ini` (the "Display type" row on the Display and remote
page) says what the HDMI picture is made for. The remote display always sends
plain colour.

| Value | Menu text | Cost | Source |
|-------|-----------|------|--------|
| `generic` | Generic RGB | none | Pure RGB, no processing. The default. |
| `rgb_light` | RGB monitor, light scanlines | 1.0M a field | Dark rows at 3/4 brightness. |
| `rgb_strong` | RGB monitor, strong scanlines | 1.2M a field | Dark rows at 3/8 brightness. |
| `mono_green` | Monochrome, green (P1) | none | P1 phosphor, peak 525 nm. |
| `mono_amber` | Monochrome, amber (P3) | none | P3 phosphor, peak 602 nm. |
| `mono_white` | Monochrome, white (P4) | none | P4 phosphor, white. |

The cost is the extra busiest field over the same loop with the type off, and is
what `bbc_cost` judges against the board; a board that cannot hold 50 Hz with a
type uses `generic` and the menu greys the row with what it needs. The figures
live in `src/frontend/bbc_display.c`. They are counted in QEMU; the field times
measured on each board are in [boards.md](boards.md).

## Scanlines

The dark half of each scanline is darker by the level's depth. A stretched
picture keeps the whole screen: a row that straddles the bright and dark halves
is dimmed in proportion, so every scanline carries the same light. Where the
rows to a scanline are a whole number, as at 4:3 and whole numbers, the dark
rows are whole rows; with three rows to a scanline (1024x768) one is dark,
so a whole-number picture carries a little more light than a graded one. See the Scanlines section of the architecture notes.

## Monochrome

Each of the eight physical colours is shown as its luminance, with the ITU-R
BT.601 weights (0.299 R, 0.587 G, 0.114 B), scaled into the phosphor colour
below. The map is built once with the presenter's colour table, so nothing is
added per pixel or per field.

The peak wavelengths are those of the standard phosphor table (Phosphor,
Wikipedia, "Standard phosphor types"): P1 is willemite, Zn2SiO4:Mn, green, 525
nm; P3 is Zn8:BeSi5O19:Mn, yellow, 602 nm; P4 is a white mix of two phosphors
(ZnS:Ag and (Zn,Cd)S:Ag), so it has no single peak. The table gives no
chromaticity coordinates, so the RGB value shown for each is a choice made by
eye, not a published figure: 0x33FF66 (green), 0xFFB000 (amber), 0xFFFFFF
(white).

A screendump over the control port is the plain colour picture, not the
monochrome look; only the HDMI output is tinted.

## Not yet offered

Named RGB monitors (Microvitec Cub, Philips CM8833: scanline depth, aperture
mask, bloom) need dot pitch, spot size and scanline depth from the monitors'
service data. None is on hand to cite, so none is set.

Composite PAL and RF are designed but not built. The method is a horizontal
filter on each cached source line, before the scale: a luma low-pass, a chroma
bandwidth limit near 1.3 MHz against 5 MHz for luma, and a fixed four-phase
crawl; RF adds a slow noise term and a wider luma low-pass. It works on source
pixels (at most 640 by 256 a field), so the cost does not depend on the picture
size. Estimated at 1 to 2 ms a field on a Pi 4 and 3 to 5 ms on a Pi 3B+,
unmeasured, so it would be judged through `bbc_cost` like the scanline types,
and probably not fit a Pi 3B+ beside a stretched picture.
