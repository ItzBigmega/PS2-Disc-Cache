/* PowerPC detour code generator for 32-bit PS3 addresses. GPL-3.0-or-later.
 *
 * Pure functions: they only encode instructions into a caller-supplied word
 * array and never touch memory or call the system, so they run unchanged on a
 * host (tests/test_hook.c) and inside the PRX (overlay.c).
 *
 * Same technique as the VshFpsCounter project (webMAN-MOD/_Projects_): the
 * first instructions of the target function are replaced by a far jump
 * (lis/ori/mtctr/bctr through r0) and are re-created, with relative branches
 * rewritten, in a trampoline that jumps back to the rest of the function. */
#ifndef PS2DC_DETOUR_H
#define PS2DC_DETOUR_H

typedef unsigned int dt_u32;

/* A function descriptor built on the stack and then called through a cast
 * pointer ((void(*)(...))&desc)(...) looks unused to GCC, which deletes the
 * stores that fill it and calls through uninitialised memory. This forces the
 * stores to be emitted before the call. Use it after filling every such
 * descriptor. */
#define DT_FENCE(p) __asm__ __volatile__("" : : "r"(p) : "memory")

#define DT_BO_ALWAYS 20u
#define DT_LIS_R0(x)   (0x3C000000u | ((x) & 0xFFFFu))          /* lis   r0,x        */
#define DT_ORI_R0(x)   (0x60000000u | ((x) & 0xFFFFu))          /* ori   r0,r0,x     */
#define DT_CLRLDI_R0   0x78000020u                              /* clrldi r0,r0,32   */
#define DT_MTCTR_R0    0x7C0903A6u                              /* mtctr r0          */
#define DT_STD_R0_RED  0xF801FFD0u                              /* std   r0,-0x30(r1)*/
#define DT_LD_R0_RED   0xE801FFD0u                              /* ld    r0,-0x30(r1)*/
#define DT_BCCTR(bo,bi,lk) (0x4C000420u | ((bo) << 21) | ((bi) << 16) | (lk))

/* lis sign-extends: an address >= 0x80000000 needs its upper 32 bits cleared. */
static inline unsigned dt_far_len(dt_u32 target, int preserve) {
 return (4u + (target >= 0x80000000u ? 1u : 0u) + (preserve ? 2u : 0u)) * 4u;
}
/* Far jump/branch to an absolute 32-bit address using r0 and CTR.
 * preserve: r0 is saved in the red zone and restored just before the branch.
 * Returns the number of 32-bit words written. */
static inline unsigned dt_far(dt_u32 *o, dt_u32 target, int linked, int preserve, unsigned bo, unsigned bi) {
 unsigned n = 0;
 if (preserve) o[n++] = DT_STD_R0_RED;
 o[n++] = DT_LIS_R0(target >> 16);
 o[n++] = DT_ORI_R0(target);
 if (target >= 0x80000000u) o[n++] = DT_CLRLDI_R0;
 o[n++] = DT_MTCTR_R0;
 if (preserve) o[n++] = DT_LD_R0_RED;
 o[n++] = DT_BCCTR(bo, bi, linked ? 1u : 0u);
 return n;
}

/* Errors returned by dt_build_tramp. */
#define DT_ERR_RANGE    (-1)   /* a branch in the saved code jumps into the saved code */
#define DT_ERR_BRANCH   (-2)   /* conditional branch that decrements CTR: not supported */
#define DT_ERR_CAP      (-3)   /* output array too small */

/* Builds the trampoline for a function at orig_addr whose first hook_len bytes
 * (orig[0 .. hook_len/4-1]) are going to be overwritten.
 * Returns the number of words written, or a negative DT_ERR_*. */
static inline int dt_build_tramp(dt_u32 *out, unsigned cap, const dt_u32 *orig, dt_u32 orig_addr, unsigned hook_len) {
 unsigned n = 0, i, k = hook_len / 4;
 for (i = 0; i < k; i++) {
  dt_u32 ins = orig[i], at = orig_addr + i * 4, op = ins >> 26;
  if ((op == 18 || op == 16) && !(ins & 2)) {          /* relative b / bc */
   dt_u32 off, target;
   unsigned bo = DT_BO_ALWAYS, bi = 0;
   if (op == 18) {
    off = ins & 0x03FFFFFCu;
    if (off & 0x02000000u) off |= 0xFC000000u;
   } else {
    off = ins & 0xFFFCu;
    if (off & 0x8000u) off |= 0xFFFF0000u;
    bo = (ins >> 21) & 31u;
    bi = (ins >> 16) & 31u;
    if (!(bo & 4u)) return DT_ERR_BRANCH;
   }
   target = at + off;
   if (target >= orig_addr && target < orig_addr + hook_len) return DT_ERR_RANGE;
   if (n + dt_far_len(target, 1) / 4 > cap) return DT_ERR_CAP;
   n += dt_far(out + n, target, (int)(ins & 1u), 1, bo, bi);
  } else {
   if (n + 1 > cap) return DT_ERR_CAP;
   out[n++] = ins;                                     /* everything else: copy as is */
  }
 }
 if (n + dt_far_len(orig_addr + hook_len, 1) / 4 > cap) return DT_ERR_CAP;
 n += dt_far(out + n, orig_addr + hook_len, 0, 1, DT_BO_ALWAYS, 0);
 return (int)n;
}
#endif
