#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<'C'
#include <assert.h>
#include <stdio.h>
#include "pcm_crc_fast.h"
static uint32_t t[8][256],shift[8][16],ref[256],words[MYY_STREAM_WORDS];
static _Alignas(4) uint8_t bytes[2052];
static volatile uint32_t dma[MYY_STREAM_WORDS];
int main(void){
    myy_crc_fast_init(t);myy_crc_shift_init(shift,t);myy_pcm_crc_init(ref);
    uint32_t seed=123456789;
    for(unsigned j=0;j<MYY_STREAM_WORDS;j++){
        seed=1664525u*seed+1013904223u;words[j]=seed;
        for(unsigned k=0;k<4;k++)bytes[4*j+k]=(uint8_t)(seed>>(8*k));
    }
    for(unsigned offset=0;offset<4;offset++)for(unsigned len=0;len<=2048;len++){
        uint32_t c=0x734acd88u;
        for(unsigned j=0;j<len;j++)c=ref[(c^bytes[offset+j])&255u]^(c>>8);
        assert(myy_crc_fast_bytes(t,0x734acd88u,bytes+offset,len)==c);
    }
    uint32_t expected=myy_pcm_crc_block(ref,words);
    assert(myy_crc_fast_block(t,words)==expected);
    for(unsigned j=0;j<MYY_STREAM_WORDS;j++){
        words[j]^=1u<<(j%32);
        assert(myy_crc_fast_block(t,words)==myy_pcm_crc_block(ref,words));
        assert(myy_crc_fast_block(t,words)!=expected);words[j]^=1u<<(j%32);
    }
    for(unsigned len=0;len<=2048;len+=8){
        uint32_t a=0x12345678u,b=a;
        assert(myy_crc_equal_pcm(t,&a,&b,bytes,words,len));
        assert(a==b&&a==myy_crc_fast_bytes(t,0x12345678u,bytes,len));
        if(len){bytes[len-1]^=1; a=b=0x12345678u;
            assert(!myy_crc_equal_pcm(t,&a,&b,bytes,words,len));
            assert(a==0x12345678u&&b==a);bytes[len-1]^=1;}
    }
    uint32_t a=1,b=2;assert(!myy_crc_equal_pcm(t,&a,&b,bytes,words,2048));
    /* Nonzero initial states and repeated blocks; compare independent byte reference. */
    uint32_t state=~0u,refstate=state;
    for(unsigned j=0;j<1024;j++){
        unsigned index=j%MYY_STREAM_WORDS;
        seed=1664525u*seed+1013904223u;words[index]=seed;
        for(unsigned k=0;k<4;k++)bytes[4*index+k]=(uint8_t)(seed>>(8*k));
        uint32_t slot=state,block=0;
        assert(myy_crc_full_pair(t,shift,&state,&slot,bytes,words,&block));
        for(unsigned k=0;k<2048;k++)refstate=ref[(refstate^bytes[k])&255u]^(refstate>>8);
        assert(state==refstate&&slot==state&&block==myy_pcm_crc_block(ref,words));
        uint32_t old=state;bytes[j%2048]^=1;
        assert(!myy_crc_full_pair(t,shift,&state,&slot,bytes,words,&block));
        assert(state==old&&slot==old);bytes[j%2048]^=1;
        slot=state^1u;assert(!myy_crc_full_pair(t,shift,&state,&slot,bytes,words,&block));
    }
    /* Fused copy must produce identical CRC state and actual DMA payload.
     * Mismatch can dirty the unpublished slot but must never commit CRC state. */
    for(unsigned j=0;j<1024;j++){
        unsigned idx=j%MYY_STREAM_WORDS;words[idx]^=j+1u;
        for(unsigned k=0;k<4;k++)bytes[4*idx+k]=(uint8_t)(words[idx]>>(8*k));
        uint32_t raw=0x12345678u,slot=raw,block=0,other=raw,other_slot=raw,other_block=0;
        assert(myy_crc_full_pair(t,shift,&other,&other_slot,bytes,words,&other_block));
        assert(myy_crc_full_pair_copy(t,shift,&raw,&slot,bytes,words,dma,&block));
        assert(raw==other&&slot==other_slot&&block==other_block&&myy_crc_fast_block(t,dma)==block);
        for(unsigned k=0;k<MYY_STREAM_WORDS;k++)assert(dma[k]==words[k]);
        bytes[j%2048]^=1;uint32_t prev=raw;
        assert(!myy_crc_full_pair_copy(t,shift,&raw,&slot,bytes,words,dma,&block));
        assert(raw==prev&&slot==prev);bytes[j%2048]^=1;
        slot^=1;assert(!myy_crc_full_pair_copy(t,shift,&raw,&slot,bytes,words,dma,&block));
        slot=raw;assert(!myy_crc_full_pair_copy(t,shift,&raw,&slot,bytes+1,words,dma,&block));
    }
    puts("PASS 1024 fused copy/CRC cases, mismatch, unaligned, unequal-state fallback and independent DMA readback");
    puts("PASS 1024 sequential full-block CRC combines, independent reference, mismatch and unequal-state rejection");
    puts("PASS exact paired CRC, mismatch and unequal-state fallback");
    puts("PASS slicing-by-eight CRC: 8196 align/length cases; 512 DMA word corruptions");
}
C
cc -std=c11 -O2 -Wall -Wextra -Werror -I ports/s31 "$T/t.c" -o "$T/t"
"$T/t"
