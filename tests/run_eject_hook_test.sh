#!/bin/sh
# Runtime test of the Remove Disc detour under qemu-user (ppc64 big-endian, ELFv1): the real overlay/overlay.c
# built with -DHOST_TEST -DOVERLAY_HOOK, the entry stubs of hook_stub.S and hook_stub_eject.S, and a stand-in for the
# VSH function. Needs: gcc-powerpc64-linux-gnu, libc6-dev-ppc64-cross, qemu-user.
set -e
cd "$(dirname "$0")/.."
powerpc64-linux-gnu-gcc -mabi=elfv1 -static -no-pie -std=gnu11 -O1 -fno-builtin -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 \
    -Wall -Wextra -Werror -Wno-misleading-indentation -Itests \
    tests/test_eject_hook.c tests/test_eject_targets.S overlay/hook_stub.S overlay/hook_stub_eject.S overlay/hook_stub_exec.S -o /tmp/test_eject_hook -lm
qemu-ppc64 /tmp/test_eject_hook
