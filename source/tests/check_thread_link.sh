#!/bin/sh
# Link the actual RV32 ilp32f thread code with minimal external stubs.
# Not a bootable firmware; does not emulate CLIC, FPU, or the S31 SDK.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/stubs.c" <<'C'
#include <stdint.h>
#include <stddef.h>
#include "thread_runtime.h"
void *memset(void *p,int c,size_t n){unsigned char *d=p;while(n--)*d++=(unsigned char)c;return p;}
void *memcpy(void *p,const void *q,size_t n){unsigned char *d=p;const unsigned char *s=q;while(n--)*d++=*s++;return p;}
uint32_t myy_s31_wall_cycles(void){return 0;}
int esp_rom_printf(const char *fmt,...){(void)fmt;return 0;}
void probe_link_entry(void){(void)myy_thread_poll(0,true);for(;;){}}
C
clang --target=riscv32-unknown-elf -march=rv32imafc_zicsr -mabi=ilp32f -O2 -ffreestanding -fno-builtin -fno-stack-protector -msmall-data-limit=0 -Wall -Wextra -Werror -I kernel -I ports/s31 -nostdlib -fuse-ld=lld -Wl,--no-undefined,-e,probe_link_entry kernel/thread.c kernel/service_sync.c kernel/arena.c ports/s31/thread_runtime.c ports/s31/thread_switch.S ports/virt/arith.c "$T/stubs.c" -o "$T/thread-link.elf"
echo 'PASS RV32 ilp32f new thread engine + runtime + assembly link with minimal SDK stubs (link-only)'
