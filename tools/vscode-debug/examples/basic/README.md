# BBC BASIC example

`main.bas` is a BASIC program with a two-pass assembler block: the routine at
`count` counts to ten in `&70`, and the program prints the result.

1. Open this folder in VS Code and open `main.bas`. The file opens as BBC
   BASIC.
2. Run "Acorn: Send this BASIC file and run" (the play button in the editor
   title bar). The Pi tokenises the listing, loads it and types `RUN`.
3. To debug it, send the file without running ("Acorn: Send BASIC program"),
   press F5 on "Attach to the Pi", and click in the gutter beside a numbered
   line. The machine stops when BASIC reaches that line, and the "BASIC
   variables" scope shows `total%`, `pass%`, `code%` and the rest.
4. Type `RUN` at the machine, or use "Acorn: Run BASIC program".

The assembled routine is ordinary machine code at `code%`, so its instructions
can be stepped from the Disassembly view once the program has run past the
`NEXT` that ends the second pass.

Line breakpoints need BASIC I, II or III in the machine (see the extension's
README); the Model B's BASIC II is one.
