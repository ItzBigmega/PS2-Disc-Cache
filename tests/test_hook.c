/* Runtime test of the overlay's detour (overlay/detour.h + overlay/hook_stub.S).
 *
 * Build and run on a host with a ppc64 big-endian cross compiler and qemu-user
 * (see tests/run_hook_test.sh). It patches real functions, calls them with a
 * deliberately wrong TOC in r2 (as paf would), and checks that
 *   - the hook runs and sees this module's TOC (global data is intact),
 *   - the original function still returns the right value through the trampoline,
 *     including prologues that contain b, bc and bl (relocated branches),
 *   - removing the hook restores the original behaviour. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include "../overlay/detour.h"

typedef struct { unsigned f, t; } opd32;
opd32 hook_opd32;                       /* read by hook_stub_code */
extern unsigned char hook_stub_code[], hook_tramp[];
extern long t_plain(long), t_bc(long), t_b(long), t_bl(long);
extern long call_badtoc(unsigned long code, long arg);

static volatile int hits;
static long marker = 0x1234;            /* reached through r2: proves the TOC switch */
static unsigned g_tramp, g_toc;
static int fails;

typedef struct { unsigned long func, rtoc, env; } vopd;

long hook_main(unsigned long arg, float ft) {
 vopd o;
 (void)ft;
 o.func = g_tramp; o.rtoc = g_toc; o.env = 0;
 DT_FENCE(&o);
 if (marker == 0x1234) hits++; else hits += 1000;
 return ((long (*)(unsigned long))&o)(arg);
}

static void flush(void *a, unsigned n) {
 unsigned long p = (unsigned long)a & ~127ul, e = (unsigned long)a + n;
 for (; p < e; p += 128) __asm__ __volatile__("dcbst 0,%0\n\tsync\n\ticbi 0,%0\n\tsync\n\tisync" :: "r"(p) : "memory");
}
static void unprotect(void *a, unsigned n) {
 unsigned long pg = (unsigned long)sysconf(_SC_PAGESIZE), s = (unsigned long)a & ~(pg - 1), e = ((unsigned long)a + n + pg - 1) & ~(pg - 1);
 if (mprotect((void *)s, e - s, PROT_READ | PROT_WRITE | PROT_EXEC)) { perror("mprotect"); fails++; }
}

static unsigned saved[8], hl;
static unsigned char *patched;

static int install(void *opd) {
 unsigned long *o = (unsigned long *)opd;
 unsigned func = (unsigned)o[0], stub = (unsigned)(unsigned long)hook_stub_code, orig[8], tw[64], patch[8], i;
 int n;
 hl = dt_far_len(stub, 0);
 for (i = 0; i < hl / 4; i++) orig[i] = ((unsigned *)(unsigned long)func)[i];
 n = dt_build_tramp(tw, 64, orig, func, hl);
 if (n <= 0) return n ? n : -99;
 unprotect(hook_tramp, 256); unprotect((void *)(unsigned long)func, hl);
 memcpy(hook_tramp, tw, (unsigned)n * 4); flush(hook_tramp, (unsigned)n * 4);
 g_tramp = (unsigned)(unsigned long)hook_tramp; g_toc = (unsigned)o[1];
 memcpy(saved, orig, hl); patched = (unsigned char *)(unsigned long)func;
 dt_far(patch, stub, 0, 0, DT_BO_ALWAYS, 0);
 memcpy(patched, patch, hl); flush(patched, hl);
 return n;
}
static void removehook(void) { memcpy(patched, saved, hl); flush(patched, hl); }

static void check(const char *name, long got, long want) {
 if (got != want) { printf("FAIL %s: got %ld want %ld\n", name, got, want); fails++; }
}

static void run(const char *name, void *fn, long a, long want) {
 unsigned long code = ((unsigned long *)fn)[0];
 int h0, n;
 check(name, call_badtoc(code, a), want);                       /* baseline, no hook */
 n = install(fn);
 if (n <= 0) { printf("FAIL %s: install -> %d\n", name, n); fails++; return; }
 h0 = hits;
 check(name, call_badtoc(code, a), want);                       /* hooked */
 if (hits != h0 + 1) { printf("FAIL %s: hook hits %d -> %d\n", name, h0, hits); fails++; }
 check(name, call_badtoc(code, a), want);
 removehook(); h0 = hits;
 check(name, call_badtoc(code, a), want);                       /* unhooked again */
 if (hits != h0) { printf("FAIL %s: hook still called after removal\n", name); fails++; }
 printf("ok   %-8s (%d words of trampoline)\n", name, n);
}

int main(void) {
 setvbuf(stdout, NULL, _IONBF, 0);
 unsigned long *ho = (unsigned long *)hook_main;
 unsigned t[64], i;
 hook_opd32.f = (unsigned)ho[0]; hook_opd32.t = (unsigned)ho[1];

 run("plain", t_plain, 3, 8);
 run("bc",    t_bc,    0, 0);
 run("bc",    t_bc,    7, 107);
 run("b",     t_b,     5, 16);
 run("bl",    t_bl,    9, 1010);

 /* error paths: a branch into the bytes being overwritten, and a CTR-decrementing bc */
 { unsigned o[4] = { 0x48000008u, 0x60000000u, 0x60000000u, 0x60000000u };   /* b .+8 */
   if (dt_build_tramp(t, 64, o, 0x1000, 16) != DT_ERR_RANGE) { printf("FAIL range check\n"); fails++; } }
 { unsigned o[4] = { 0x42000020u, 0x60000000u, 0x60000000u, 0x60000000u };   /* bdnz .+0x20 */
   if (dt_build_tramp(t, 64, o, 0x1000, 16) != DT_ERR_BRANCH) { printf("FAIL bdnz check\n"); fails++; } }
 { unsigned o[4] = { 0x60000000u, 0x60000000u, 0x60000000u, 0x60000000u };
   if (dt_build_tramp(t, 3, o, 0x1000, 16) != DT_ERR_CAP) { printf("FAIL capacity check\n"); fails++; } }

 /* addresses >= 0x80000000 need the extra clrldi; dump the words for objdump */
 { unsigned o[5] = { 0x7C0802A6u, 0xF8010010u, 0xF821FF91u, 0x38630005u, 0x60000000u };   /* mflr/std/stdu/addi/nop */
   int n = dt_build_tramp(t, 64, o, 0x90001000u, dt_far_len(0xA0002000u, 0));
   FILE *f = fopen("/tmp/tramp_high.bin", "wb");
   if (n <= 0 || !f) { printf("FAIL high-address tramp\n"); fails++; }
   else { for (i = 0; i < (unsigned)n; i++) { unsigned char b[4] = { t[i] >> 24, t[i] >> 16, t[i] >> 8, t[i] }; fwrite(b, 1, 4, f); } fclose(f); } }

 if (fails) { printf("%d FAILURES\n", fails); return 1; }
 printf("PASS\n");
 return 0;
}
