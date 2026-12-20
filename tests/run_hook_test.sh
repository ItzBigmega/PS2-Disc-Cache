#!/bin/sh
# Runtime test of the overlay detour under qemu-user (ppc64 big-endian, ELFv1).
# Needs: gcc-powerpc64-linux-gnu, libc6-dev-ppc64-cross, qemu-user.
set -e
cd "$(dirname "$0")/.."
powerpc64-linux-gnu-gcc -mabi=elfv1 -static -no-pie -O1 -Wall -Wextra \
    tests/test_hook.c tests/test_hook_targets.S overlay/hook_stub.S -o /tmp/test_hook
qemu-ppc64 /tmp/test_hook
echo "--- trampoline for a function at 0x90001000 jumping back above 0x80000000:"
powerpc64-linux-gnu-objdump -D -b binary -m powerpc:common64 -EB /tmp/tramp_high.bin | tail -n +8
