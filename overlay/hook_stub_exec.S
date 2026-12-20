/* Entry stub and trampoline buffer for the detour on the XMB's "game start" (VSH 0x12a55c, the call of a plugin method by name).
 * "gameExec" goes through it). Included by gen_module.py (PRX build) and by the host test. The stub keeps r3..r10 as
 * they are (it only uses r0, r12 and the stack), so the arguments reach exec_main and, through the trampoline, the
 * original. Its int result is what the caller gets back.
 * exec_main calls the original through hook_tramp_exec (or not); r3 is not touched after the call. */
 .text
 .balign 16
 .globl hook_stub_exec_code
hook_stub_exec_code:
 mflr 0
 std 0,16(1)
 stdu 1,-144(1)
 std 2,112(1)
 lis 12,hook_opd32_exec@ha
 addi 12,12,hook_opd32_exec@l
 lwz 0,0(12)
 lwz 2,4(12)
 mtctr 0
 bctrl
 ld 2,112(1)
 addi 1,1,144
 ld 0,16(1)
 mtlr 0
 blr

 .balign 128
 .globl hook_tramp_exec
hook_tramp_exec:
 .space 256
