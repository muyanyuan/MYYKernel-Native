#!/bin/sh
set -eu
# Legacy filename; the removed synthetic triple workload is no longer executed.
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<'C'
#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
static _Alignas(4) uint8_t work[16384],reference[16384];
C
sed -n '/^typedef uint32_t compare_word/,/^\/\* Each candidate/p' ports/s31/sd_resident.c | sed '$d' >> "$T/t.c"
cat >> "$T/t.c" <<'C'
int main(void){
 for(unsigned a=0;a<4;a++)for(unsigned b=0;b<4;b++)for(unsigned n=0;n<=515;n++){
   memset(work,0x5a,sizeof(work));memset(reference,0x5a,sizeof(reference));
   assert(same(work+a,reference+b,n));
   for(unsigned i=0;i<n;i++){reference[b+i]^=1;assert(!same(work+a,reference+b,n));reference[b+i]^=1;}
 }
 puts("PASS aligned/unaligned comparison all lengths 0..515, each byte mismatch");
}
C
cc -std=c11 -Wall -Wextra -Werror -O2 "$T/t.c" -o "$T/t"; "$T/t"
