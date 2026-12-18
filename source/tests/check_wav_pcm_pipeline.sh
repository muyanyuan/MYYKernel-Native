#!/bin/sh
# Execute the actual PCM publisher/checker extracted from the hardware TU.
# Mock only source and fences; no simulated I2S/analog claim.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "pcm_engine.h"
#include "wav_source.h"
#include "source_control.h"
#define MYY_WAV_PLAYER 1
#define FENCE() ((void)0)
static myy_wav_source wav_src;
static uint8_t wav_raw[MYY_I2S_FRAMES*8u];
static uint32_t wav_words[MYY_STREAM_WORDS];
static uint32_t wav_data_crc,wav_slot_crc,wav_end_block;
static bool wav_mode,wav_prefix,wav_eof,fail;
static unsigned wav_error;
static myy_source_control source_ctl;
static volatile uint32_t stream_buf[MYY_PCM_POOL][MYY_STREAM_WORDS],pcm_ready,pcm_tag[MYY_PCM_POOL];
static uint32_t pcm_crc[MYY_PCM_POOL],crc_table[256];
static uint8_t sample_byte(uint64_t pos){return (uint8_t)(pos*71u+139u);}
wav_result myy_wav_read_limit(myy_wav_source *s,uint8_t *raw,uint32_t *out,unsigned *frames,unsigned limit){
    if(fail)return WAV_IO;
    uint64_t left=s->info.frames-s->frames;unsigned n=left>256?256:(unsigned)left;if(n>limit)n=limit;
    for(unsigned i=0;i<n*s->info.align;i++)raw[i]=sample_byte(s->frames*s->info.align+i);
    if(!wav_unpack(&s->info,raw,n,out))return WAV_FORMAT;
    s->frames+=n;*frames=n;return WAV_OK;
}
C
sed -n '/^static uint32_t wav_crc_bytes(/,/^}/p' ports/s31/i2s_probe.c >> "$T/check.c"
sed -n '/^static bool pcm_fill(/,/^static AUDIO_IRAM void stream_fault/{ /^static AUDIO_IRAM void stream_fault/d; p; }' ports/s31/i2s_probe.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
#ifndef TEST_BITS
#define TEST_BITS 24u
#endif
int main(void){
    myy_source_init(&source_ctl);myy_pcm_crc_init(crc_table);wav_mode=true;wav_prefix=true;wav_data_crc=wav_slot_crc=~0u;
    wav_src.info=(wav_info){.frames=10001,.rate=192000,.bits=TEST_BITS,.channels=2,.align=TEST_BITS/4u};
    for(unsigned b=0;b<3;b++){assert(pcm_fill(b)&&pcm_check(b));for(unsigned i=0;i<512;i++)assert(stream_buf[b][i]==0);}
    assert(wav_src.frames==0);wav_prefix=false;
    uint32_t dcrc=~0u,scrc=~0u;unsigned valid_frames=0;
    for(unsigned b=3;b<43;b++){
        if(b>=32)myy_source_retire(&source_ctl,b-32);
        assert(pcm_fill(b)&&pcm_check(b)&&pcm_ready==b+1u);
        unsigned n=10001-valid_frames<256?10001-valid_frames:256;
        for(unsigned i=0;i<n*2u;i++){
            uint64_t off=(uint64_t)valid_frames*wav_src.info.align+i*(TEST_BITS/8u);uint32_t v=0;
            for(unsigned j=0;j<TEST_BITS/8u;j++){uint8_t q=sample_byte(off+j);dcrc=crc_table[(dcrc^q)&255u]^(dcrc>>8);v|=(uint32_t)q<<(8*j);}
            v<<=32u-TEST_BITS;assert(stream_buf[MYY_PCM_INDEX(b)][i]==v);scrc=myy_pcm_crc_word(crc_table,scrc,v);
        }
        for(unsigned i=n*2u;i<512;i++)assert(stream_buf[MYY_PCM_INDEX(b)][i]==0);
        valid_frames+=n;
    }
    assert(wav_eof&&wav_end_block==43&&valid_frames==10001&&dcrc==wav_data_crc&&scrc==wav_slot_crc);
    for(unsigned b=11;b<43;b++)myy_source_retire(&source_ctl,b);
    assert(source_ctl.retired==10001);
    assert(pcm_fill(43)&&pcm_check(43));for(unsigned i=0;i<512;i++)assert(stream_buf[MYY_PCM_INDEX(43)][i]==0);
    wav_src.frames=0;wav_eof=false;fail=true;assert(!pcm_fill(44)&&pcm_ready==44&&wav_error==WAV_IO);
    wav_mode=false;assert(pcm_fill(44)&&pcm_check(44));for(unsigned i=0;i<512;i++)assert(stream_buf[MYY_PCM_INDEX(44)][i]==myy_stream_word(44,i));
    /* Real publisher with pause/volume holds spanning the ring multiple
     * times; raw and slot CRC and verified valid-frame count must survive. */
    fail=false;wav_mode=true;wav_prefix=false;wav_eof=false;wav_src.frames=0;
    wav_data_crc=wav_slot_crc=~0u;myy_source_init(&source_ctl);
    unsigned b=0;
    while(!wav_eof){
        if(b==8||b==55){source_ctl.paused=true;myy_source_hold(&source_ctl,b,false);}
        if(b==49||b==91){source_ctl.paused=false;myy_source_hold(&source_ctl,b,false);}
        if(b==2||b==5||b==51||b==94){source_ctl.volume=(b%10)+1;myy_source_hold(&source_ctl,b,true);assert(source_ctl.hold==source_ctl.paused);}
        uint64_t before=wav_src.frames;
        if(b>=32)myy_source_retire(&source_ctl,b-32);
        assert(pcm_fill(b)&&pcm_check(b));
        if(source_ctl.hold){assert(wav_src.frames==before);for(unsigned i=0;i<512;i++)assert(stream_buf[MYY_PCM_INDEX(b)][i]==0);}
        b++;assert(b<150);
    }
    for(unsigned i=b-32;i<b;i++)myy_source_retire(&source_ctl,i);
    assert(source_ctl.retired==10001&&wav_data_crc==dcrc&&wav_slot_crc==scrc);
    /* Reopened source at a seek offset: fresh ring and CRC for the suffix,
     * no retired prefix counted, and zero-filled tail remains verified. */
    wav_src.frames=777;wav_prefix=true;wav_eof=false;wav_data_crc=wav_slot_crc=~0u;myy_source_init(&source_ctl);
    b=0;unsigned suffix=0;uint32_t suffix_crc=~0u;
    assert(pcm_fill(b++)&&pcm_check(0));for(unsigned i=0;i<512;i++)assert(stream_buf[0][i]==0);
    wav_prefix=false;
    while(!wav_eof){if(b>=32)myy_source_retire(&source_ctl,b-32);assert(pcm_fill(b)&&pcm_check(b));unsigned n=source_ctl.frames[MYY_PCM_INDEX(b)];
        for(unsigned i=0;i<n*wav_src.info.align;i++)suffix_crc=crc_table[(suffix_crc^sample_byte((uint64_t)(777+suffix)*wav_src.info.align+i))&255u]^(suffix_crc>>8);
        suffix+=n;b++;
    }
    for(unsigned i=b>32?b-32:0;i<b;i++)myy_source_retire(&source_ctl,i);
    assert(suffix==10001-777&&source_ctl.retired==10001-777&&wav_data_crc==suffix_crc);
    puts("PASS actual PCM publisher seek suffix: fresh ring, silent prefix, exact retired suffix and segment CRC");
    puts("PASS real PCM publisher pause/resume and pending live volume: multiple ring wraps, no source consumption on hold, exact valid-frame count and CRC");
    puts("PASS actual WAV PCM publisher: 10001 frames, silence prefix/EOF, ring wrap, raw/slot CRC, failure no publication, synthetic fallback");return 0;
}
C
for bits in 24 32; do
${CC:-cc} -DTEST_BITS=$bits -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 "$T/check.c" kernel/wav_pcm.c -o "$T/check"
"$T/check"
done
