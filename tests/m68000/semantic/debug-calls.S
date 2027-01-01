/* AS3000 DebugTool: measure supervisor stack consumption at vector 3.
   D0 high word = JSR, low word = BSR. A1 points at the saved vector. */
    .text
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
    moveq   #0,%d0
    .word   0x4eba,0x0001   /* JSR d16(PC), odd target */
after_jsr:
    bra.s   failed
capture:
    movea.l %a1,%a0
    suba.l  %sp,%a0
    move.w  %a0,%d0
    cmpi.w  #0x4eba,6(%sp)
    bne.s   check_bsr
    lea     after_jsr(%pc),%a0
    bsr.s   check_return
    movea.l %a1,%sp
    swap    %d0
    .word   0x6101          /* BSR.s +1, odd target */
after_bsr:
    bra.s   failed
check_bsr:
    cmpi.w  #0x6101,6(%sp)
    bne.s   failed
    lea     after_bsr(%pc),%a0
    bsr.s   check_return
    bra.s   restore
failed:
    moveq   #-1,%d0
restore:
    movea.l %a1,%sp
    move.l  (%sp)+,0x000c:w
    move.w  %d1,%sr
done:
    rts
check_return:
    cmpi.w  #18,%d0
    bne.s   done
    /* Skip this helper's return PC and the 14-byte exception frame. */
    cmpa.l  18(%sp),%a0
    bne.s   failed
    rts
