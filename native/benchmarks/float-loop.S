/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Sum 1.5f exactly D1 times through the toolchain's software float ABI. */
    .text
    .globl _start
_start:
    move.l  %d1,%d2
    moveq   #0,%d0
1:  move.l  #0x3fc00000,-(%sp)
    move.l  %d0,-(%sp)
    bsr.w   __addsf3
    addq.l  #8,%sp
    subq.l  #1,%d2
    bne.s   1b
    moveq   #0,%d1
    .globl finished
finished:
    nop
