/* Targets for tests/test_exec_hook.c (ppc64 big-endian, ELFv1).
 * t_vsh_exec stands for the VSH plugin lookup (name in r3): its first six instructions are the real
 * ones of paf 0xf21655f3 (lis r9,0x73 / mflr r0 / stdu r1,-0x70(r1) / std r0,0x80(r1) / clrldi r4,r3,32 / li r0,0), it does not use r2,
 * and it returns 1000 so that a test can tell that it really ran. t_other_exec has a different prologue: the hook must refuse it.
 * call_badtoc4(code,a,b,c,d) calls code(a,b,c,d) with a wrong TOC in r2, like the VSH's caller with the VSH's TOC. */
 .section ".opd","aw"
 .align 3
 .globl t_vsh_exec
t_vsh_exec: .quad .Lt_vsh_exec,.TOC.@tocbase,0
 .globl t_other_exec
t_other_exec: .quad .Lt_other_exec,.TOC.@tocbase,0
 .globl call_badtoc4
call_badtoc4: .quad .Lcall_badtoc4,.TOC.@tocbase,0

 .text
 .balign 4
.Lt_vsh_exec:
 lis 9,0x73
 mflr 0
 stdu 1,-0x70(1)
 std 0,0x80(1)
 clrldi 4,3,32
 li 0,0
 li 3,1000
 ld 0,0x80(1)
 addi 1,1,0x70
 mtlr 0
 blr

.Lt_other_exec:
 stdu 1,-0x90(1)
 mflr 0
 mr 30,4
 li 3,9
 addi 1,1,0x90
 mtlr 0
 blr

.Lcall_badtoc4:
 mflr 0
 std 0,16(1)
 stdu 1,-144(1)
 std 2,112(1)
 mtctr 3
 mr 3,4
 mr 4,5
 mr 5,6
 mr 6,7
 li 2,0x55
 bctrl
 ld 2,112(1)
 addi 1,1,144
 ld 0,16(1)
 mtlr 0
 blr
