#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
for mode in default legacy; do
    opt=''; [ "$mode" = default ] || opt='-DMYY_SERVICE_LEGACY_ATOMICS=1'
    for f in kernel/service_sync.c kernel/service_probe.c; do
        clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin -Wall -Wextra -Werror $opt -I kernel -c "$f" -o "$T/$(basename "$f").$mode.o"
    done
    clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -std=c11 -O2 -ffreestanding -fno-builtin $opt -I kernel -S kernel/service_sync.c -o "$T/service-$mode.s"
    ${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -pthread $opt -I kernel kernel/service_sync.c kernel/service_probe.c kernel/arena.c tests/test_service_sync.c -o "$T/test-service-$mode"
    "$T/test-service-$mode"
done
! grep -Eq '\b(lr|sc)\.w' "$T/service-default.s"
grep -q 'amoswap.w.aqrl' "$T/service-default.s"
grep -q 'amoswap.w.rl' "$T/service-default.s"
echo 'PASS RV32 default service_sync no LR/SC retry path; AMO acquire/release (clang object/assembly, no target execution)'
