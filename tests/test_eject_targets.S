/* Targets for tests/test_eject_hook.c (ppc64 big-endian, ELFv1).
 * t_vsh_eject stands for the VSH function behind the XMB's "Remove Disc" (paf export 0x55f2c2a6): the same first
 * instructions as the real one (stdu / mflr / std / mr / std ...), "lis r3,0x101" (the optical drive) among its first
 * 64 instructions, no use of r2, no arguments, and it returns 7 so that a test can tell that it really ran.
 * t_other_func has the same prologue but never loads the drive: the hook must refuse to patch it. */
 .section ".opd","aw"
 .align 3
 .globl t_vsh_eject
t_vsh_eject: .quad .Lt_vsh_eject,.TOC.@tocbase,0
 .globl t_other_func
t_other_func: .quad .Lt_other_func,.TOC.@tocbase,0
 .globl call_badtoc0
call_badtoc0: .quad .Lcall_badtoc0,.TOC.@tocbase,0

 .text
 .balign 4
.Lt_vsh_eject:
 stdu 1,-256(1)
 mflr 0
 std 31,248(1)
 mr 31,1
 std 30,240(1)
 std 0,272(1)
 li 0,0
 li 26,0
 addi 3,31,112
 addi 4,31,120
 lis 3,0x101
 sldi 3,3,32
 ori 3,3,6
 li 3,7
 ld 31,248(1)
 ld 30,240(1)
 ld 0,272(1)
 addi 1,1,256
 mtlr 0
 blr

.Lt_other_func:
 stdu 1,-256(1)
 mflr 0
 std 31,248(1)
 mr 31,1
 std 30,240(1)
 std 0,272(1)
 li 3,9
 ld 31,248(1)
 ld 30,240(1)
 ld 0,272(1)
 addi 1,1,256
 mtlr 0
 blr

/* long call_badtoc0(unsigned long code): calls code() with a wrong TOC in r2, like paf's caller with paf's own TOC. */
.Lcall_badtoc0:
 mflr 0
 std 0,16(1)
 stdu 1,-144(1)
 std 2,112(1)
 mtctr 3
 li 2,0x55
 bctrl
 ld 2,112(1)
 addi 1,1,144
 ld 0,16(1)
 mtlr 0
 blr
