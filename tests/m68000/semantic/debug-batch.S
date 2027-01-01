/* Assemble from this directory. Keep the tested single-call entry at 0.
   The wrapper patches its six-byte instruction slot before each call. */
    .include "debug-faults.S"

batch:
    movem.l %d2/%a2-%a3,-(%sp)
    lea     cases(%pc),%a2
    lea     start+0xe0(%pc),%a3
    moveq   #13,%d2
    bra.s   next
    /* The odd operand is scratch +101 ($65). Keep it outside code. */
    .org    0x68
next:
    lea     fault(%pc),%a0
    move.l  (%a2)+,(%a0)+
    move.w  (%a2)+,(%a0)
    bsr.s   start
    tst.l   %d0
    bmi.s   finish
    swap    %d0
    move.b  %d0,(%a3)+
    swap    %d0
    move.b  %d0,(%a3)+
    dbra    %d2,next
    moveq   #14,%d0
finish:
    movem.l (%sp)+,%d2/%a2-%a3
    rts
    .include "debug-cases.inc"
