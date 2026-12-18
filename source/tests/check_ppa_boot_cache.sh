#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
python3 - "$tmp/t.c" <<'PY'
from pathlib import Path
import sys
src=Path('ports/s31/ppa_probe.c').read_text()
helper=src[src.index('#define PPA_CACHE_STEP'):src.index('static bool fill_case(')]
Path(sys.argv[1]).write_text('''#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
static _Alignas(128) uint8_t buf[460928];
static unsigned calls,feeds,off,fail_at;
static bool myy_s31_cache_sync(void *p,uint32_t n,uint32_t op){
 assert(p==buf+off && n && n<=16384 && !(n%128) && op==7);
 calls++; if(calls==fail_at)return false; off+=n; return true;
}
static void myy_rwdt_feed(void){feeds++;}
'''+helper+'''
int main(void){
 assert(boot_cache_sync(buf,sizeof(buf),7));
 assert(off==sizeof(buf)&&calls==29&&feeds==29);
 for(unsigned k=1;k<=29;k++){
   calls=feeds=off=0;fail_at=k;
   assert(!boot_cache_sync(buf,sizeof(buf),7));
   assert(calls==k&&feeds==k-1&&off==(k-1)*16384u);
 }
 puts("PASS exact 460928-byte range, 29 chunks, all 29 failure points stop without feeding");
}
''')
PY
cc -std=c11 -Wall -Wextra -Werror "$tmp/t.c" -o "$tmp/t"; "$tmp/t"
