# Label files

The VS Code debugger reads symbols from the files listed in the launch
configuration's `symbols`. The format is recognised from the content. The command line client reads the
same files with `--symbols FILE` (repeatable) or `ACORN_SYMBOLS`; it ignores
`bank=N`.

| Source | File | Gives |
| --- | --- | --- |
| ld65 `--dbgfile` | `build/game.dbg` | labels, source files and lines, macro and include lines |
| ld65 `-Ln` | `build/game.lbl` (`al 001900 .start`) | labels |
| BeebAsm `-labels` or the `-d` listing | `build/game.lbl` | labels |
| plain | any other text file | labels |

## Plain format

One label per line, a name, `=` or `equ`, and a number. Anything after `;` or
`#` is a comment. Lines that do not match are ignored.

    ; sprite engine
    start    = &1900
    screen   = $3000
    mask     equ 0x7F00
    counter  = 112         ; a bare number is decimal here
    entry    = &8000 ; bank=4

Numbers are `&` or `$` or `0x` for hex, and otherwise decimal. Values above
`&FFFF` are skipped. `bank=N` in the comment places the label in sideways ROM
bank N, so breakpoints and addresses apply to that bank.

## Source lines

ld65 debug files carry line records, so a breakpoint can go on any line that
assembles to code, in the main file or an included one. A macro line that
expands in several places is one breakpoint at each expansion.

BeebAsm writes no line table. List the source files in `sources`; a breakpoint
on a line that starts with `.label` stops at that label, and any other line is
reported as unverified. This holds for included files too.
