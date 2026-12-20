/* Entry stub and trampoline buffer for the detour on the XMB's "Remove Disc" (paf export 0x55f2c2a6).
 * Included by gen_module.py (PRX build) and by tests/test_eject_hook.c (host test), like hook_stub.S, which it
 * copies: the patched first instructions of the VSH function jump to hook_stub_eject_code, which loads this
 * module's TOC from hook_opd32_eject {func, toc} (filled in at runtime from the descriptor of eject_main) and
 * calls it. eject_main calls the original through hook_tramp_eject (or not) and its int result is what this
 * stub returns to the caller: r3 is not touched after the call. */
 .text
 .balign 16
 .globl hook_stub_eject_code
hook_stub_eject_code:
 mflr 0
 std 0,16(1)
 stdu 1,-144(1)
 std 2,112(1)
 lis 12,hook_opd32_eject@ha
 addi 12,12,hook_opd32_eject@l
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
 .globl hook_tramp_eject
hook_tramp_eject:
 .space 256
