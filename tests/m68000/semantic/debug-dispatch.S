/* 68000 register-only byte operations. No exception handler or vector writes.
   D0 = source, D1 = destination, D2 = input pair, D3 = initial CCR,
   D4 = rolling signature, D5 = opcode count, D6 = flag mask. */
    .ifdef full_bcd
    .set decimal_mask,0x1f
    .else
    .set decimal_mask,0x15
    .endif
    .text
start:
    movem.l %d2-%d7/%a2,-(%sp)
    lea     operations(%pc),%a0
    lea     results(%pc),%a1
    moveq   #(operations_end-operations)/4-1,%d5
dispatch:
    lea     slot(%pc),%a2
    move.w  (%a0)+,(%a2)
    move.w  (%a0)+,%d6
    moveq   #4,%d3
sweep:
    moveq   #0,%d4
    moveq   #0,%d2
pair:
    moveq   #0,%d0
    move.b  %d2,%d0
    moveq   #0,%d1
    move.w  %d2,%d1
    lsr.w   #8,%d1
    move.w  %d3,%ccr
slot:
    addx.b  %d0,%d1
    move.w  %sr,%d0
    and.w   %d6,%d0
    lsl.w   #8,%d0
    move.b  %d1,%d0
    add.l   %d0,%d4
    move.l  %d4,%d7
    lsl.l   #8,%d7
    lsl.l   #2,%d7
    add.l   %d7,%d4
    move.l  %d4,%d7
    lsr.l   #6,%d7
    eor.l   %d7,%d4
    addq.w  #1,%d2
    bne.s   pair
    move.l  %d4,(%a1)+
    eori.w  #16,%d3
    btst    #4,%d3
    bne.s   sweep
    dbra    %d5,dispatch
    lea     results(%pc),%a0
    moveq   #(operations_end-operations)/2-1,%d1
    moveq   #0,%d0
combine:
    rol.l   #5,%d0
    add.l   (%a0)+,%d0
    dbra    %d1,combine
    movem.l (%sp)+,%d2-%d7/%a2
    rts
operations:
    .word   0xd300,0x1f  /* ADDX.B D0,D1 */
    .word   0x9300,0x1f  /* SUBX.B D0,D1 */
    .word   0xc300,decimal_mask  /* ABCD D0,D1 */
    .word   0x8300,decimal_mask  /* SBCD D0,D1 */
    .ifdef full_bcd
    .word   0x4801,decimal_mask  /* NBCD D1, ignoring D0 */
    .endif
operations_end:
    .org    0x80
results:
