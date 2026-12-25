# Cassette tapes

The Model B, B+, Master 128 and Electron read tapes from UEF and CSW files,
from WAV recordings of a cassette recorder and from the text capture format
the test harness uses. Saving appends to a UEF. The menu lists tapes from `software/tapes/` on the card.

## Formats

The format is found from the file's first bytes, whatever its name. A gzip
file is inflated first (UEF files are very often gzipped under a `.uef`
name), up to 64 MB. A file that is none of these is refused with a short
reason in the menu.

| Format | Source |
|---|---|
| UEF 0.10, plain or gzip | The UEF file format draft specification 0.10, document draft 28 (10 January 2006), by Thomas Harte with additions by Fraser Ross and Greg Cook, read from the published text. |
| CSW 1 and 2, run length and zlib | The CSW 2.0 specification (Kevin Thacker). Version 2 header extensions are skipped. |
| WAV, PCM 8 or 16 bit, mono or stereo, 8 to 48 kHz | A recording of a real tape, or of a recorder's output. Played from the card through the audio decoder below. |
| Text capture | `BBC-CASSETTE-CAPTURE 1`, see `docs/synthetic-fixtures.md`. |

### UEF chunks

| Chunk | Use |
|---|---|
| &0100 | Implicit data: start bit, eight data bits, stop bit. |
| &0102 | Explicit bit data. The first byte gives the unused bits at the end and is itself part of the data, as the specification's pseudo code reads. Not checked against another player. |
| &0104 | Defined data: 7 or 8 data bits, parity N, E or O, up to eight stop bits, a negative count adds the extra short wave. |
| &0110, &0111 | Carrier, and carrier around a dummy &AA byte. |
| &0112, &0116 | Gaps, as an integer (n / 2400 s at the default frequency) or in seconds. |
| &0113, &0117 | Base frequency (600 to 2400 Hz) and data baud (300 or 1200). |
| &0114 | Security cycles, with the leading and trailing pulses. |
| &0000, &0001, &0005, &0120, &0130, &0131 | Describe the tape; no effect on loading. |

Skipped, with the chunk id logged once: multiplexed data (&0101), phase
change (&0115), data packets of other sizes, other bauds, and any chunk this
list does not name. Phase and the line level are not tracked because the
receivers only use the time between edges. A chunk that claims more bytes
than the file has ends the tape there.

## How it plays

`tape_src` turns the file into transition times on demand, in 16 MHz ticks,
and the cassette receivers consume them as they did the old edge list. Only
the decoded file is held (a UEF of the size of a cassette side is tens of
kilobytes; as edges it was megabytes) and rewinding costs nothing. The
fractional tick is carried between edges so a long tape does not drift. Baud
is the receiver's business: the ACIA divider on the BBC family, the fixed
1200 baud ULA on the Electron, so 300 baud tapes load on the BBC family only.

## Saving

`SAVE` and `*SPOOL` record bytes at the point the machine loads each frame,
so the file gets data chunks and carrier, not a waveform to decode. Frames
in the usual 8N1 format become &0100, others &0104; idle carrier is &0110;
each recording states its baud with &0117.

Two seconds after the motor stops, the output is added after the last whole
chunk of the inserted UEF and the file is replaced through a temporary file,
so a failed write leaves the old one. A gzip tape stays gzip, written with
stored blocks, so it grows to the full size. The tape is then read in again,
which rewinds it. Output always goes to the end, never over earlier blocks.

The output is dropped, with a line in the log, when no tape is in, when the
file is read-only (FAT attribute), or when the tape is a CSW or a capture.
A failed write is retried every two seconds, three tries in all, and logged as not saved; then the output is dropped.

## Audio recordings

`tape_wav` reads a WAV from the card in 8 KB pieces as the tape plays and
feeds the samples to `tape_pcm`, so a recording of any length plays in fixed
memory. Channels are averaged. WAVE_FORMAT_EXTENSIBLE with PCM samples is
accepted; float, 24 bit and compressed files are refused.

`tape_pcm` is the decoder, and it does not know about files: `tape_pcm_push`
takes mono 16 bit samples (any rate from 8 to 48 kHz), `tape_pcm_pop` returns
transition times and `tape_pcm_level` the signal span for a level meter. A
live source, such as audio sent over the network or by Bluetooth, uses the
same three calls. The queue holds 64 edges and push stops when it is full, so
the caller pops before pushing more.

Two envelopes follow the highest and lowest recent samples, and their midpoint
is the zero line. This copes with level, DC offset and polarity. A transition
is accepted when the signal is a quarter of the span beyond the midpoint, and
its time is the last midpoint crossing before that, interpolated to a
65536th of a sample, so noise below that does not make edges and the rate
does not limit the timing. A span under 0.8 percent of full scale counts as
silence and gives no edges, so carrier detect drops on a gap.

Limits: the decoder does not correct tape speed. Edge times follow the nominal
sample rate, so a recording played fast or slow reaches the receiver as it is
and loads while the error is within the receiver's tolerance (about 5
percent; the tests use 4). Hiss above a quarter of the span, or dropouts
longer than the envelope decay (about 0.2 s), can lose or add edges.

## Menu

Disc drives, Cassette tape: insert from the file browser (`.uef`, `.csw`, `.wav` and
`.cass` only), eject, rewind (the row shows the time and block, "01:20  block
3 of 9"; the total length is found by one pass over the tape the first time the menu asks, not when the tape goes in), and "New blank tape", which writes the next free `TAPEnnn.UEF`
in `software/tapes/` and puts it in the deck.

## Not done

- Fast loading. A trap on the filing system differs on four operating
  systems, and running the machine unthrottled while the motor is on would
  change frame pacing, audio and display timing.
- Saving to CSW or WAV (the output of a save is added to a UEF only), overwriting blocks in the middle of a tape.
- 300 baud on the Electron.
- Gap chunks (&0112) on saves: silence is written as the idle carrier, &0110.
- A read-ahead for WAV tapes: the card is read inside the machine tick, one piece at a time, so a slow card read can cost a field while a recording plays.

## Tests

`tools/make_tapes.py` builds the synthetic tapes (a one-line BASIC program as
cassette filing system blocks, as UEF, gzip UEF, CSW and WAV, at both bauds;
the WAVs are clean, inverted, quiet, offset in level, 8 bit, stereo and at
22.05 and 44.1 kHz).
`tape_src_test` checks edge times, every chunk, damaged input and a fuzz
loop; `tape_pcm_test` decodes tones at five rates, with noise, offset,
inversion and speed error; `tape_wav_test` covers the file formats and
streaming; `tape_write_test` checks the recorder and the file append. Scenarios
under `test/scenarios/cassette/` load the program (from UEF, CSW and WAV) on all four machines and
save and reload it.
