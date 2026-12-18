#!/bin/sh
# Exercise the real source_start branch with mock hardware, not MMIO.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "wav_source.h"
#include "release_identity.h"
#include "source_control.h"
#define MYY_NORMAL_PLAYER 1
#define MYY_SOURCE_ANALOG 1
#define MYY_SOURCE_ANALOG_HIGH 0
#define MYY_WAV_ANALOG 0
#define esp_rom_printf printf
static st_service st;
static myy_wav_source wav_src;
static myy_source_control source_ctl;
static unsigned stream_state=2,source_result,wav_error,wav_end_block,wav_data_crc,wav_slot_crc,wav_pace_hz,stream_rate;
static unsigned source_dac_open_us,source_dac_close_us,source_dac_volume_max_us,source_active_poll_gap;
static bool sd_test_request;
static bool wav_mode,wav_prefix,wav_analog,wav_hp_armed,wav_eof,wav_resume_pending,source_exclude_gap,irq_owned;
static uint32_t source_generation;
#if MYY_WAV_CONTINUOUS
static bool cross_notice;static struct {bool ready;} cross_next;
static void cross_reset(void){cross_notice=cross_next.ready=false;}
#endif
static bool source_seek_pending,source_keep_decoder,source_tail_rejected;
#if MYY_MP3_PLAYER
static fs_entry source_open_entry;
static unsigned source_open_slices,source_open_max_us,mock_steps;
static bool mock_defer;
static wav_result mock_index_error;
static void myy_rwdt_feed(void){}
#endif
static uint64_t flac_prime_report_at;
#define MYY_I2S_REF_HZ 16000000u
static unsigned source_seek_steps,source_seek_permille,source_index_slices,source_index_max_us;static uint64_t source_index_total_us;static uint64_t source_offset;
/* Low-rate analog fixture never admits high-rate digital prefill. */
static bool wav_hires_pipeline;
static unsigned hires_prefill,hires_submits,hires_waits;
static void myy_sd_resident_hires_session_begin(void){assert(0 && "unexpected high-rate session");}
bool myy_wav_hires_flac_supported(const myy_wav_source *s){(void)s;return false;}
static bool myy_sd_resident_flac32_ready(void){return false;}
static bool myy_sd_resident_async_can_start(void){assert(0 && "unexpected high-rate prefill");return false;}
bool st_hires_supported(st_service *s,uint32_t h){(void)s;(void)h;assert(0);return false;}
static bool myy_sd_resident_hires_prefetch(uint32_t h){(void)h;assert(0);return false;}
static bool myy_sd_resident_async_drain(void){assert(0);return false;}
static unsigned pcm_ready=32;static struct {unsigned completed;} stream_ring;
static bool source_launch(void);
static bool myy_s31_wav_clock_check(unsigned ms){(void)ms;return true;}
static unsigned restored_level=99;static bool volume_ok=true;
static bool myy_s31_dac_source_volume(unsigned level){assert(wav_prefix&&wav_analog);restored_level=level;return volume_ok;}
static bool myy_s31_wav_active(void){return stream_state==1u&&wav_mode;}
static bool available=true,dac_ready=true,init_ok=true,stopped=true,rate_ok=true,begin_ok=true,analog_ok=true;
static unsigned init_calls,close_calls,open_calls,rate=48000,bits=24;
static wav_result parse_result;
unsigned myy_source_format(const char *name){return !strcmp(name,"MYYTEST.FLAC")?2u:1u;}
static st_service *myy_sd_resident_service(void){return available?&st:0;}
static bool ref_ready(void){return true;}
static bool i2s_tx_stopped(void){return stopped;}
static unsigned cyc(void){return 0;}
bool myy_s31_normal_rate_ok(unsigned r){(void)r;return rate_ok;}
bool myy_s31_dac_is_ready(void){return dac_ready;}
bool myy_s31_dac_prepare(void){init_calls++;return dac_ready=init_ok;}
static void myy_s31_dac_hold_reset(void){dac_ready=false;}
static bool myy_s31_dac_wav_open(void){open_calls++;return analog_ok;}
static bool stream_begin_case(void){if(!begin_ok)return false;stream_state=1;stream_rate=wav_src.info.rate;return true;}
void myy_wav_close(myy_wav_source *s){assert(s->live);s->live=false;s->mp3_open_pending=false;close_calls++;}
wav_result myy_wav_open_entry(myy_wav_source *s,st_service *v,const fs_entry *e){(void)v;(void)e;assert(!s->live);if(parse_result)return parse_result;s->live=true;s->frames=0;s->info=(wav_info){.rate=rate,.bits=bits,.channels=2,.frames=1000};return WAV_OK;}
wav_result myy_wav_open(myy_wav_source *s,st_service *v){return myy_wav_open_entry(s,v,0);}
#if MYY_MP3_PLAYER
wav_result myy_wav_open_entry_deferred(myy_wav_source *s,st_service *v,const fs_entry *e){
    wav_result err=myy_wav_open_entry(s,v,e);
    if(!err&&mock_defer){s->mp3=true;s->mp3_open_pending=true;s->service=v;mock_steps=0;}
    return err;
}
wav_result myy_wav_open_step(myy_wav_source *s){
    assert(s->live&&s->mp3_open_pending);
    if(mock_index_error){myy_wav_close(s);return mock_index_error;}
    if(++mock_steps==3){s->mp3_open_pending=false;s->mp3_indexed=true;s->trim_count_verified=true;}
    return WAV_OK;
}
#endif
wav_result myy_wav_seek_pcm(myy_wav_source *s,uint64_t frame){s->frames=frame;return WAV_OK;}
wav_result myy_wav_seek_index(myy_wav_source *s,unsigned pos,uint64_t *target){(void)s;(void)pos;(void)target;return WAV_OK;}
static void stream_finish(unsigned result,const char *why){(void)why;if(!source_keep_decoder||result!=4u)myy_wav_close(&wav_src);wav_mode=false;stream_state=2;source_result=result;}
C
sed -n '/^static bool source_wide_muted(void)/p' ports/s31/i2s_probe.c >> "$T/check.c"
sed -n '/^static void source_reset_for_seek(/,/^bool myy_s31_wav_start(void)/{ /^bool myy_s31_wav_start(void)/d; p; }' ports/s31/i2s_probe.c >> "$T/check.c"
# Exercise the exact deferred branch of source_control_poll, without MMIO.
cat >> "$T/check.c" <<'C'
#if MYY_MP3_PLAYER
static void deferred_poll(void){
C
sed -n '/^        if(wav_src.mp3_open_pending){/,/^        }/p' ports/s31/i2s_probe.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
}
static void deferred_cancel(void){
C
sed -n '/^    if(source_seek_pending){source_seek_pending=false;myy_wav_close/ p' ports/s31/i2s_probe.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
}
#endif
int main(void){fs_entry e={.name="test.wav"};st.online=true;
    assert(source_start(&e)&&source_result==0&&open_calls==1&&init_calls==0);stream_finish(2,"EOF");
    assert(source_start(&e)&&open_calls==2&&init_calls==0);stream_finish(2,"EOF");
    dac_ready=false;assert(source_start(&e)&&init_calls==1&&open_calls==3);stream_finish(2,"EOF");
    dac_ready=false;stopped=false;assert(!source_start(&e)&&source_result==3&&init_calls==1&&!wav_src.live);stopped=true;
    init_ok=false;assert(!source_start(&e)&&source_result==3&&init_calls==2&&!wav_src.live);init_ok=true;
    rate=192000;assert(!source_start(&e)&&source_result==5&&init_calls==2&&!wav_src.live);rate=48000;
    parse_result=WAV_FORMAT;assert(!source_start(&e)&&source_result==5&&init_calls==2);
    parse_result=WAV_IO;assert(!source_start(&e)&&source_result==3&&init_calls==2);
    parse_result=WAV_FORMAT;st.online=false;assert(!source_start(&e)&&source_result==3);st.online=true;parse_result=WAV_OK;
    rate_ok=false;assert(!source_start(&e)&&source_result==5);rate_ok=true;
    begin_ok=false;assert(!source_start(&e)&&source_result==3&&init_calls==3&&!wav_src.live);begin_ok=true;
    analog_ok=false;assert(!source_start(&e)&&source_result==3&&!wav_src.live&&!dac_ready);analog_ok=true;
    assert(source_start(&e)&&init_calls==4);stream_finish(2,"EOF");
    irq_owned=true;assert(!source_start(&e)&&source_result==3);irq_owned=false;
    available=false;assert(!source_start(&e)&&source_result==3);
    assert(close_calls==10);available=true;
    assert(source_start(&e));unsigned pcm_closes=close_calls;source_ctl.volume=0;source_ctl.paused=true;
    assert(myy_s31_source_seek(&e,500)&&source_offset==500&&wav_src.frames==500&&source_ctl.paused&&source_ctl.hold&&restored_level==0&&source_ctl.applied==0);
    assert(myy_s31_source_seek(&e,1000)&&source_offset==999&&wav_src.frames==999);
    assert(myy_s31_source_seek(&e,0)&&source_offset==0&&wav_src.frames==0&&source_ctl.volume==0);assert(close_calls==pcm_closes);
    volume_ok=false;assert(!myy_s31_source_seek(&e,300)&&source_result==3&&!wav_src.live);
    volume_ok=true;assert(source_start(&e));wav_src.mp3=true;wav_src.frames=200;unsigned closes=close_calls;
    assert(myy_s31_source_seek(&e,500)&&source_seek_pending&&wav_src.frames==200&&close_calls==closes&&wav_src.live);
    assert(myy_s31_source_seek(&e,700)&&source_seek_pending&&source_offset==700&&close_calls==closes);
    wav_src.frames=400;assert(myy_s31_source_seek(&e,100)&&source_seek_pending&&wav_src.frames==0&&close_calls==closes+1);
    source_seek_pending=false;myy_wav_close(&wav_src);
    assert(source_start_at(&e,0,false,0)&&source_ctl.volume==0&&source_ctl.applied==0&&restored_level==0);stream_finish(2,"EOF");
    assert(source_start_at(&e,0,false,7)&&source_ctl.volume==7&&source_ctl.applied==7&&restored_level==7);stream_finish(2,"EOF");
    assert(source_start_at(&e,0,false,999)&&source_ctl.volume==10&&source_ctl.applied==10&&restored_level==10);stream_finish(2,"EOF");
#if MYY_WAV_CONTINUOUS
    wav_src.mp3=wav_src.flac=false;assert(source_start(&e));cross_notice=true;cross_next.ready=true;
    unsigned prior_closes=close_calls;source_ctl.volume=3;
    assert(myy_s31_source_seek(&e,500)&&source_offset==500&&wav_src.frames==500&&source_ctl.volume==3&&close_calls==prior_closes+1&&!cross_notice&&!cross_next.ready);
    stream_finish(2,"EOF");puts("PASS pending continuous boundary seek reopens explicitly selected entry");
#endif
#if MYY_MP3_PLAYER
    wav_src.mp3=wav_src.flac=false;mock_defer=true;unsigned opens_before=open_calls;
    assert(source_start_at(&e,0,false,7)&&source_seek_pending&&wav_src.mp3_open_pending&&open_calls==opens_before);
    deferred_poll();assert(source_seek_pending&&mock_steps==1&&open_calls==opens_before);
    assert(myy_s31_source_seek(&e,777)&&source_seek_permille==777&&mock_steps==1);
    assert(myy_s31_source_seek(&e,0)&&source_seek_permille==0);
    source_ctl.volume=3;deferred_poll();assert(mock_steps==2&&open_calls==opens_before);
    deferred_poll();assert(!source_seek_pending&&!wav_src.mp3_open_pending&&open_calls==opens_before+1&&source_ctl.volume==3);
    stream_finish(2,"EOF");
    assert(source_start_at(&e,0,false,8));deferred_poll();deferred_cancel();
    assert(!source_seek_pending&&!wav_src.live&&!wav_src.mp3_open_pending&&source_result==4u);
    assert(source_start_at(&e,500,true,2));deferred_poll();deferred_poll();deferred_poll();
    assert(source_seek_pending&&!wav_src.mp3_open_pending&&source_offset==500&&source_ctl.paused&&source_ctl.volume==2);
    deferred_cancel();
    assert(source_start(&e));mock_index_error=WAV_FORMAT;deferred_poll();assert(!source_seek_pending&&!wav_src.live&&source_result==5u);
    assert(source_start(&e));mock_index_error=WAV_IO;deferred_poll();assert(!source_seek_pending&&!wav_src.live&&source_result==3u);
    puts("PASS actual deferred MP3 start: no premature DAC, retarget, volume, pause, cancellation, file rejection and IO stop");
#endif
#if MYY_MP3_PLAYER
    mock_defer=false;
#endif
    bits=32;unsigned before_open=open_calls,before_init=init_calls;
    assert(!source_start(&e)&&source_result==5&&!wav_src.live&&open_calls==before_open&&init_calls==before_init);
    puts("PASS 32-bit source blocked before analog open/rearm");
    fs_entry marker={.name="MYYTEST.FLAC"};bits=24;rate=48000;
    assert(!myy_s31_source_start_sd_test(&marker)&&source_result==3&&!wav_src.live&&!sd_test_request&&open_calls==before_open);
    assert(!myy_s31_source_start_sd_test(&e)&&!sd_test_request&&open_calls==before_open);
    puts("PASS wrong marker spec and extension rejected before analog open");
    puts("PASS actual start with saved mute, saved level, and safe max clamp while silent prefix active");
    puts("PASS forward decoder reuse, pending retarget, backward reopen");
    puts("PASS actual seek restart: midpoint/end/start, pause and mute restored while prefix silent, DAC failure stops");
    puts("PASS actual source_start: repeated EOF/reopen, DAC safe rearm/refusal, rate/file skip, IO and hardware failure stop, state/offline checks");
}
C
for cross in 0 1; do
    ${CC:-cc} -DMYY_MP3_PLAYER=1 -DMYY_WAV_CONTINUOUS=$cross -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 "$T/check.c" -o "$T/check"
    "$T/check"
done
