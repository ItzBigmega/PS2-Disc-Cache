/* Entry stub and trampoline buffer for the pafFrameworkBegin detour.
 * Included by gen_module.py (PRX build) and by tests/test_hook.c (host test).
 *
 * hook_stub_code is where the patched first instructions of the paf function
 * jump to. It is entered with paf's TOC in r2, so it loads this module's TOC
 * from hook_opd32 {func, toc} (filled in at runtime from the C function's
 * descriptor) and calls hook_main with the original arguments (r3, f1) intact.
 * It never returns to paf by itself: hook_main calls the original function
 * (through hook_tramp) and returns here.
 *
 * hook_tramp is the trampoline buffer. It lives in .text because that is the
 * only executable segment; it is written through the debug syscall. */
 .text
 .balign 16
 .globl hook_stub_code
hook_stub_code:
 mflr 0
 std 0,16(1)
 stdu 1,-144(1)
 std 2,112(1)
 lis 12,hook_opd32@ha
 addi 12,12,hook_opd32@l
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
 .globl hook_tramp
hook_tramp:
 .space 256
