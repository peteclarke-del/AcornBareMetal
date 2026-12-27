   10REM Counts to ten in assembler and prints the result.
   20DIM code% 64
   30FOR pass% = 0 TO 2 STEP 2
   40  P% = code%
   50  [OPT pass%
   60  .count
   70  LDX #0
   80  .again
   90  INX
  100  STX &70
  110  CPX #10
  120  BNE again
  130  RTS
  140  ]
  150NEXT pass%
  160CALL count
  170total% = ?&70
  180PRINT "The routine counted to "; total%
  190END
