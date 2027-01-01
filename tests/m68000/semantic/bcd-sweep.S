/* Run the actual DebugTool bytes, then emit (CCR, result) for every input.
 * Linked at $4000 so $7000 is reachable by absolute short addressing.
 * D6 = incoming CCR, D7 = destination:source, A2 = output cursor.
 */
    .text
    .globl _start
_start:
    jsr     dispatcher
    move.l  %d0,signature
    lea     results,%a2
    move.l  %a2,%d2
    moveq   #36,%d3
    bsr     emit
    move.l  %sp,%a6

    .macro register_pair instruction
    move.w  %d6,%ccr
    \instruction %d0,%d1
    move.w  %sr,%d4
    .endm

    .macro memory_pair instruction
    lea     operand+1,%a0
    lea     operand+3,%a1
    move.b  %d0,-1(%a0)
    move.b  %d1,-1(%a1)
    move.w  %d6,%ccr
    \instruction -(%a0),-(%a1)
    move.w  %sr,%d4
    cmpa.l  #operand,%a0
    bne     fail
    cmpa.l  #operand+2,%a1
    bne     fail
    move.b  (%a1),%d1
    .endm

    .macro stack_pair instruction
    lea     operand+4,%sp
    move.b  %d0,-2(%sp)
    move.b  %d1,-4(%sp)
    move.w  %d6,%ccr
    \instruction -(%sp),-(%sp)
    move.w  %sr,%d4
    cmpa.l  #operand,%sp
    bne     fail
    move.b  (%sp),%d1
    move.l  %a6,%sp
    .endm

    .macro negate mode
    /* D1.W is zero for indexed mode. */
    lea     operand,%a0
    move.b  %d0,(%a0)
    .ifc \mode,2(%a0)
    subq.l  #2,%a0
    .endif
    .ifc \mode,-(%a0)
    addq.l  #1,%a0
    .endif
    move.w  %d6,%ccr
    nbcd    \mode
    move.w  %sr,%d4
    .ifc \mode,%d0
    move.b  %d0,%d1
    .else
    move.b  operand,%d1
    .endif
    .endm

    .macro sweep operation, argument, pairs=65536
    moveq   #0,%d6
flags\@:
    lea     samples,%a2
    moveq   #0,%d7
pair\@:
    moveq   #0,%d0
    move.b  %d7,%d0
    move.w  %d7,%d1
    lsr.w   #8,%d1
    \operation "\argument"
    andi.w  #31,%d4
    move.b  %d4,(%a2)+
    move.b  %d1,(%a2)+
    addq.l  #1,%d7
    cmpi.l  #\pairs,%d7
    bne     pair\@
    move.l  #samples,%d2
    move.l  #2*\pairs,%d3
    bsr     emit
    addq.w  #1,%d6
    cmpi.w  #32,%d6
    bne     flags\@
    .endm

    sweep register_pair,abcd
    sweep memory_pair,abcd
    sweep stack_pair,abcd
    sweep register_pair,sbcd
    sweep memory_pair,sbcd
    sweep stack_pair,sbcd
    sweep negate,%d0,256
    sweep negate,(%a0),256
    sweep negate,(%a0)+,256
    sweep negate,-(%a0),256
    sweep negate,2(%a0),256
    sweep negate,"0(%a0,%d1.w)",256
    sweep negate,0x7000.w,256
    sweep negate,0x7000.l,256
    moveq   #0,%d1
    bra.s   exit
fail:
    moveq   #1,%d1
exit:
    moveq   #1,%d0
    trap    #0
emit:
    moveq   #4,%d0
    moveq   #1,%d1
    trap    #0
    cmp.l   %d3,%d0
    bne.s   fail
    rts

    .org 0x2000
dispatcher:
    .incbin "dispatch.bin"
results:
    .space 32
signature:
    .long 0
    .org 0x3000
operand:
    .space 4
    .bss
    .balign 4
samples:
    .space 131072
