/* DebugTool scratch routine for the AlphaSmart DragonBall CPU.
   Enter as a function, with scratch bytes 0..127 reserved. */
    .text
    .balign 2
start:
    move.w  %sr,%d1
    moveq   #-2,%d0
    btst    #13,%d1
    beq.s   done
    ori.w   #0x0700,%sr
    move.l  0x000c:w,-(%sp)
    movea.l %sp,%a1
    lea     capture(%pc),%a0
    move.l  %a0,0x000c:w
    moveq   #-3,%d0
    cmpa.l  0x000c:w,%a0
    bne.s   restore
    lea     start+101(%pc),%a0
    moveq   #0,%d0
fault:
    tst.w   (%a0)+
marker:
    nop
    moveq   #-1,%d0
    bra.s   restore
capture:
    move.l  10(%sp),%d0
    bra.s   measure
restore:
    move.l  (%sp)+,0x000c:w
    move.w  %d1,%sr
done:
    rts
measure:
    movea.l %a1,%sp
    lea     fault(%pc),%a1
    sub.l   %a1,%d0
    swap    %d0
    lea     start+101(%pc),%a1
    suba.l  %a1,%a0
    move.w  %a0,%d0
    bra.s   restore
