# BeebAsm example

A BBC program in BeebAsm, built into a disc image that boots and runs it.

    make          # build/game.ssd, build/game.bin, build/game.lbl
    make bin      # the program and labels only

In VS Code open this folder and press F5 on "Run on the Pi": the `build` task
runs, the disc is uploaded to the card, mounted in drive 0, the machine is
reset with SHIFT held so it boots the disc, and the debugger attaches with the
labels from `build/game.lbl`.

BeebAsm writes no source file or line data, so a breakpoint can sit only on a
line that starts with a label (`.loop` here): list the source in `sources` and
the debugger maps each such line to its label. Any other line shows as
unverified. Function breakpoints on a label name always work.

Edit `.vscode/launch.json` for the Pi's host name. The extension asks for the control
password the first time and keeps it in VS Code secret storage.

`macros.asm` holds a macro used twice in the loop and `tick.asm` a routine
(a `.tick` label, so a breakpoint on that line works in the included file).
