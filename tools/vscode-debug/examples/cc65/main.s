; Prints a greeting, then counts in a loop at &70.
OSWRCH  = $FFEE
COUNTER = $70

        .export start

        .segment "CODE"

start:  ldx #0
print:  lda msg,x
        beq loop
        jsr OSWRCH
        inx
        bne print

loop:   inc COUNTER
        jmp loop

        .segment "RODATA"

msg:    .byte "Hello from cc65", 13, 10, 0
