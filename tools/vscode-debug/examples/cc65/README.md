# cc65 example

A BBC program in ca65, linked with ld65 to load at `&1900` and run from a
disc image.

    make          # build/game.ssd, build/game.dbg, build/game.lbl
    make bin      # the program and symbols only

`make` needs `ca65` and `ld65` from cc65, and `beebasm` to write the disc
image (`!BOOT` runs `Game`). In VS Code open this folder, press F5 on
"Run on the Pi": the `build` task runs, the disc is uploaded to the card,
mounted in drive 0, the machine is reset with SHIFT held so it boots the disc,
and the debugger attaches with the symbols from `build/game.dbg`. Breakpoints
set on source lines resolve through the `line` records ld65 writes, so any line
that assembles to code can hold one.

Edit `.vscode/launch.json` for the Pi's host name. The extension asks for the control
password the first time and keeps it in VS Code secret storage.

`macros.inc` holds a macro used twice in the loop and `tick.inc` a routine, so
breakpoints in included files and in macro bodies can be tried.
