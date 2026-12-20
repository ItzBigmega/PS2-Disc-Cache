/* Target functions for tests/test_hook.c (ppc64 big-endian, ELFv1).
 * None of them touches r2, like a leaf function of another module.
 * The first four instructions of each one are what the detour overwrites. */
 .section ".opd","aw"
 .align 3
 .globl t_plain
t_plain: .quad .Lt_plain,.TOC.@tocbase,0
 .globl t_bc
t_bc:    .quad .Lt_bc,.TOC.@tocbase,0
 .globl t_b
t_b:     .quad .Lt_b,.TOC.@tocbase,0
 .globl t_bl
t_bl:    .quad .Lt_bl,.TOC.@tocbase,0
 .globl call_badtoc
call_badtoc: .quad .Lcall_badtoc,.TOC.@tocbase,0

 .text
/* a+5: four plain instructions */
.Lt_plain:
 mflr 0
 std 0,16(1)
 stdu 1,-112(1)
 addi 3,3,5
 addi 1,1,112
 ld 0,16(1)
 mtlr 0
 blr

/* 0 -> 0, otherwise a+100: a conditional branch among the first four instructions */
.Lt_bc:
 cmpdi 3,0
 beq 1f
 mflr 0
 std 0,16(1)
 stdu 1,-112(1)
 addi 3,3,100
 addi 1,1,112
 ld 0,16(1)
 mtlr 0
1:
 blr

/* a+1+10: an unconditional branch among the first four instructions */
.Lt_b:
 addi 3,3,1
 b 2f
 nop
 nop
 nop
2:
 addi 3,3,10
 blr

/* a+1+1000: a call (bl) among the first four instructions */
.Lt_bl:
 mflr 0
 bl 3f
 std 0,16(1)
 stdu 1,-112(1)
 addi 3,3,1000
 addi 1,1,112
 ld 0,16(1)
 mtlr 0
 blr
3:
 addi 3,3,1
 blr

/* long call_badtoc(unsigned long code, long arg): calls code(arg) with a wrong TOC in r2,
 * like paf calling into the patched function with paf's own TOC. */
.Lcall_badtoc:
 mflr 0
 std 0,16(1)
 stdu 1,-144(1)
 std 2,112(1)
 mtctr 3
 mr 3,4
 li 2,0x55
 bctrl
 ld 2,112(1)
 addi 1,1,144
 ld 0,16(1)
 mtlr 0
 blr
