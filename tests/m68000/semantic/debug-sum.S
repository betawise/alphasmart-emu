/* Replacement for the 54-byte loop in debug-batch.S. Keep the same
   instruction table. Accumulate both full 16-bit deltas. */
    .include "debug-faults.S"
checksum:
    movem.l %d2-%d3/%a2,-(%sp)
    lea     cases(%pc),%a2
    moveq   #0,%d3
    moveq   #13,%d2
    bra.s   next
    .org    0x68
next:
    lea     fault(%pc),%a0
    move.l  (%a2)+,(%a0)+
    move.w  (%a2)+,(%a0)
    bsr.s   start
    tst.l   %d0
    bmi.s   finish
    rol.l   #5,%d3
    add.l   %d0,%d3
    dbra    %d2,next
    move.l  %d3,%d0
finish:
    movem.l (%sp)+,%d2-%d3/%a2
    rts
    .org    0x8a
    .include "debug-cases.inc"
