#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<'C'
#include <assert.h>
#include <stdio.h>
#include "pcm_engine.h"
#include "arena.h"
static _Alignas(64) unsigned char ram[65536];
int main(void){
    unsigned cases=0;
    for(unsigned before=0;before<4;before++)
    for(unsigned after=0;after<4;after++)
    for(unsigned i=1;i<=17;i++)
    for(unsigned k=0;k<11;k++){
        uint32_t elapsed=(uint32_t[]){0,319999,320000,639999,640000,959999,960000,960001,1279999,1280000,1280001}[k];
        for(unsigned q=0;q<=MYY_PCM_POOL;q++){
        assert(myy_wide_burst_continue(before,after,i,elapsed,q)==(before!=after&&i<(q<16?12u:8u)&&elapsed<(q<16?1280000u:q<32?960000u:640000u)));
        assert(myy_wide_refill_yield(i,q,elapsed)==(i>=16||q>=MYY_PCM_POOL||elapsed>=(q<16?1280000u:q<32?960000u:640000u)));
        }
        cases++;
    }
    for(unsigned q=0;q<=MYY_PCM_POOL;q++){
        uint32_t base=UINT32_MAX-1234u,budget=q<32u?2560000u:1600000u;
        assert(!myy_wide_ui_due(q,base+budget-1u,base));
        assert(myy_wide_ui_due(q,base+budget,base));
        assert(myy_wide_ui_due(q,base+budget+1u,base));
    }
    mya_arena a; mya_handle h,h2;void *p=0,*q=0;
    assert(mya_init(&a,ram,sizeof ram));
    assert(mya_take(&a,MYA_AUDIO,65536,64,&h,&p));
    int32_t *l=p,*r=l+4096;int64_t *side=(int64_t *)(void *)(l+8192);
    assert((uintptr_t)side%64==0 && (uint8_t *)(side+4096)==ram+sizeof ram);
    l[0]=INT32_MIN;r[4095]=INT32_MAX;side[0]=INT64_C(4294967295);side[4095]=-INT64_C(4294967295);
    assert(l[0]==INT32_MIN&&r[4095]==INT32_MAX&&side[0]==INT64_C(4294967295)&&side[4095]==-INT64_C(4294967295));
    assert(mya_put(&a,h)&&mya_get_stats(&a).free==65536);
    assert(mya_take(&a,MYA_APP,16384,64,&h2,&q));
    assert(!mya_take(&a,MYA_AUDIO,65536,64,&h,&p));
    assert(mya_take(&a,MYA_AUDIO,32768,64,&h,&p));
    assert(mya_put(&a,h)&&mya_put(&a,h2)&&mya_get_stats(&a).free==65536);
    printf("PASS %u bounded burst decisions, exact 64KiB plane layout, lease release and 32KiB fallback\n",cases);
}
C
cc -std=c11 -O2 -Wall -Wextra -Werror -I ports/s31 -I kernel "$T/t.c" kernel/arena.c -o "$T/t"
"$T/t"
python3 - <<'PY'
from pathlib import Path
s=Path('ports/s31/wav_source.c').read_text()
p=Path('ports/s31/i2s_probe.c').read_text()
assert 'decoder.wide_side=wide_side_samples;' in s
assert 'decoder.wide_side=(int64_t *)(void *)(live_wide_planes+8192)' in s
assert 'live_wide_side_sram||myy_mem_take' in s
assert 'if(myy_wide_burst_continue(steps_before,wav_src.flac_wide_steps,++wide_burst,cyc()-start,pcm_ready-stream_ring.completed))continue;' in p
assert 'wav_src.flac_wide_steps!=wide_initial' in p
assert 'wav_src.flac_wide_pending||pcm_ready-done<MYY_PCM_POOL' in p
ui=Path('ports/s31/amoled_probe.c').read_text()
assert 'bool root_ok=!ui_due||nr_post(&u.sched,u.ui_id);' in ui
assert 'if(root_ok&&active_before==1u)root_ok=nr_post(&u.sched,u.audio_id)&&nr_run(&u.sched)==1;' in ui
assert 'if(root_ok&&ui_due)root_ok=nr_run(&u.sched)==1;' in ui
assert 'if(!pcm_vq_mode||stream_state!=1u)return true;' in p
assert 'myy_crc_full_pair_copy(crc_table,crc_shift,&wav_data_crc,&wav_slot_crc,wav_raw,wav_words,stream_buf[slot],&full_crc)' in p
assert 'pcm_crc[slot]=~crc;pcm_tag[slot]=block;FENCE();pcm_ready=block+1u;' in p
print('PASS source audit: release, fallback, progress-only burst, slice-only accounting and idle cap')
PY
