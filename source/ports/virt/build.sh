#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
out=${1:-"$PWD/myykernel-virt.elf"}
clang --target=riscv32-unknown-elf -march=rv32imac_zicsr -mabi=ilp32 -ffreestanding -fno-builtin -fno-stack-protector -msmall-data-limit=0 -O2 -Wall -Wextra -Werror -I kernel -I graphics -nostdlib -fuse-ld=lld -Wl,-T,ports/virt/link.ld -Wl,--no-undefined kernel/native.c kernel/ipc.c kernel/resources.c kernel/arena.c kernel/service_sync.c kernel/service_probe.c graphics/render.c ports/virt/virt.c ports/virt/arith.c ports/virt/start.S ports/virt/trap.S -o "$out"
echo 'PASS RV32 bare-metal ELF compile and link (QEMU virt only)'
