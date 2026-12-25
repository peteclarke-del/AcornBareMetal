\ Prints a greeting, then counts in a loop at &70.
OSWRCH = &FFEE
COUNTER = &70

ORG &1900

.start
    LDX #0
.print
    LDA msg,X
    BEQ loop
    JSR OSWRCH
    INX
    BNE print

.loop
    INC COUNTER
    JMP loop

.msg
    EQUS "Hello from BeebAsm", 13, 10, 0

IF DISC
    SAVE "Game", start, P%, start
ELSE
    SAVE "build/game.bin", start, P%, start
ENDIF
