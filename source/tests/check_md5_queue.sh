#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 - "$T/test.c" <<'PY'
from pathlib import Path
import sys
s=Path('ports/s31/wav_source.c').read_text()
a=s.index('#define HASH_SLOTS'); b=s.index('\n#else\nstatic bool hash_drain',a)
code=s[a:b].replace('__asm__ volatile("rdcycle %0":"=r"(start))','start=test_cycle()').replace('__asm__ volatile("rdcycle %0":"=r"(now))','now=test_cycle()')
assert '__asm__' not in code
Path(sys.argv[1]).write_text('''#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "flac_md5.h"
static flac_md5 stream_md5;
static unsigned clock_cycles,mode;
static uint32_t test_cycle(void){return clock_cycles;}
static void esp_rom_delay_us(unsigned us){clock_cycles+=us*320u;}
void myy_wav_hash_worker(void);
static void myy_s31_idle_kick_render(void){if(mode)myy_wav_hash_worker();}
'''+code+'''
int main(void){
    uint8_t bytes[2048],a[16],b[16];flac_md5 ref;
    flac_md5_init(&stream_md5);flac_md5_init(&ref);myy_wav_hash_worker();
    for(unsigned j=0;j<97;j++){
        for(unsigned i=0;i<sizeof bytes;i++)bytes[i]=(uint8_t)(j*31u+i*17u);
        flac_md5_update(&ref,bytes,sizeof bytes);
        mode=(j%9u)==8u;
        assert(hash_submit(bytes,sizeof bytes,true));
        memset(bytes,0,sizeof bytes); /* submitted data must be copied */
    }
    mode=1;assert(hash_drain());assert(!myy_wav_hash_pending());
    flac_md5_final(&stream_md5,a);flac_md5_final(&ref,b);assert(!memcmp(a,b,16));
    assert(hash_submitted==97u&&hash_fallback==0u&&hash_helped>0u);
    /* Core1 stuck in a render callback: Core0 consumes ordered slots. */
    flac_md5_init(&stream_md5);flac_md5_init(&ref);mode=0;clock_cycles=0;
    for(unsigned j=0;j<41;j++){
        memset(bytes,(int)j,sizeof bytes);flac_md5_update(&ref,bytes,sizeof bytes);
        assert(hash_submit(bytes,sizeof bytes,true));
    }
    assert(hash_drain());assert(!myy_wav_hash_pending());
    flac_md5_final(&stream_md5,a);flac_md5_final(&ref,b);assert(!memcmp(a,b,16));
    /* A true ownership stall may fail the current track but never reset
     * the context while the worker could still be writing it. */
    flac_md5_init(&stream_md5);assert(hash_submit(bytes,sizeof bytes,true));
    assert(hash_claim());unsigned tail=atomic_load(&hash_tail);
    assert(!hash_drain());assert(clock_cycles>=640000u&&clock_cycles<=641600u);
    assert(!hash_prepare()&&!hash_submit(bytes,sizeof bytes,true));
    assert(atomic_load(&hash_tail)==tail);
    myy_wav_hash_worker();assert(atomic_load(&hash_tail)==tail);
    hash_release();assert(hash_prepare());assert(hash_recovered==1u);
    assert(!myy_wav_hash_pending());flac_md5_init(&stream_md5);flac_md5_init(&ref);
    /* Fresh track must not contain any discarded bytes. */
    for(unsigned j=0;j<33;j++){
        memset(bytes,(int)(j+100u),sizeof bytes);flac_md5_update(&ref,bytes,sizeof bytes);
        assert(hash_submit(bytes,sizeof bytes,j%7u!=0u));
    }
    mode=1;assert(hash_drain());flac_md5_final(&stream_md5,a);flac_md5_final(&ref,b);assert(!memcmp(a,b,16));
    puts("PASS ordered async, blocked renderer Core0 takeover, true-lock timeout, failed-track isolation and next-track recovery");
}
''')
PY
cc -std=c11 -O2 -Wall -Wextra -Werror -I kernel "$T/test.c" kernel/flac_md5.c -o "$T/test"
"$T/test"
