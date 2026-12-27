; Prints a greeting, then counts in a loop at &70.
OSWRCH  = $FFEE
COUNTER = $70

        .export start
        .include "macros.inc"

        .segment "CODE"

start:  ldx #0
print:  lda msg,x
        beq loop
        jsr OSWRCH
        inx
        bne print

loop:   bump COUNTER
        bump COUNTER
        jsr tick
        jmp loop

        .include "tick.inc"

        .segment "RODATA"

msg:    .byte "Hello from cc65", 13, 10, 0
