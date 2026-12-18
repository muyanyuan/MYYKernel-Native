#!/bin/sh
# Actual Core0 control functions with mocked hardware and frame counter.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "source_control.h"
#include "wav_source.h"
static bool wav_eof,wav_analog=true,wav_resume_pending,active=true,changed=true;
static unsigned irq_fault,pcm_ready=32,stream_rate=48000,source_dac_volume_max_us,calls,level,result;
static struct {uint32_t completed;} stream_ring;
static myy_wav_source wav_src;
static bool source_seek_pending,wav_prefix;static uint64_t source_offset;static unsigned wav_error,source_result,launches;static bool seek_fail,slice_mock;static unsigned slice_count;static unsigned index_polls,cache_polls;
static uint8_t wav_raw[1536];static unsigned source_seek_steps,source_seek_permille,source_index_slices,source_index_max_us;static uint64_t source_index_total_us;
static bool source_launch(void){launches++;return true;}
static void myy_rwdt_feed(void){}
void myy_wav_close(myy_wav_source *s){s->live=false;}
wav_result myy_wav_discard_frame_step(myy_wav_source *s,uint64_t target,uint8_t *r){(void)r;if(seek_fail)return WAV_IO;if(slice_mock&&slice_count++<17u){s->flac_slice_pending=true;return WAV_OK;}s->flac_slice_pending=false;uint64_t left=target-s->frames;s->frames+=left>256?256:left;return WAV_OK;}
wav_result myy_wav_seek_index(myy_wav_source *s,unsigned pos,uint64_t *target){(void)pos;(void)target;index_polls++;s->mp3_indexing=index_polls<2u;return WAV_OK;}
bool myy_wav_index_cached(myy_wav_source *s){(void)s;cache_polls++;return false;}
static myy_source_control source_ctl;
#define FENCE() ((void)0)
#define esp_rom_printf printf
static bool myy_s31_wav_active(void){return active;}
static bool myy_s31_source_analog_active(void){return active&&wav_analog;}
static uint32_t cyc(void){static uint32_t c;return c+=320;}
static bool myy_s31_dac_source_volume(unsigned v){calls++;level=v;return changed;}
static void stream_finish(unsigned v,const char *why){assert(!strcmp(why,"DAC_VOLUME"));result=v;active=false;}
C
sed -n '/^void myy_s31_source_pause(void)/,/^\/\* Core0 foreground only/{ /^\/\* Core0 foreground only/d; p; }' ports/s31/i2s_probe.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
int main(void){
    myy_source_init(&source_ctl);
    myy_s31_source_set_level(3);myy_s31_source_set_level(5);assert(!source_ctl.hold&&!source_ctl.paused);
    pcm_ready=11;myy_s31_source_control_poll();assert(!calls&&source_ctl.applied==1&&!cache_polls);
    pcm_ready=32;myy_s31_source_control_poll();assert(calls==1&&level==5&&source_ctl.applied==5&&!source_ctl.hold&&cache_polls==1);
    myy_s31_source_control_poll();assert(calls==1);
    myy_s31_source_set_level(0);myy_s31_source_control_poll();assert(calls==2&&level==0&&!source_ctl.hold);
    myy_s31_source_pause();assert(source_ctl.hold&&source_ctl.paused&&!source_ctl.announced);
    myy_s31_source_set_level(9);myy_s31_source_control_poll();assert(calls==3&&level==9&&source_ctl.hold&&!source_ctl.announced);
    stream_ring.completed=32;pcm_ready=64;myy_s31_source_control_poll();assert(source_ctl.announced);
    myy_s31_source_pause();myy_s31_source_control_poll();assert(!source_ctl.hold&&!source_ctl.paused&&!wav_resume_pending);
    myy_s31_source_set_level(99);wav_eof=true;myy_s31_source_control_poll();assert(calls==3);wav_eof=false;
    changed=false;myy_s31_source_control_poll();assert(calls==4&&level==10&&result==3&&!active);
    source_seek_pending=true;wav_prefix=true;wav_src.live=true;wav_src.frames=0;source_offset=4609;wav_src.mp3_indexing=true;
    myy_s31_source_set_level(0);assert(source_ctl.volume==0);myy_s31_source_pause();assert(source_ctl.paused&&source_ctl.boundary==0);
    myy_s31_source_control_poll();assert(source_seek_pending&&wav_src.mp3_indexing&&!wav_src.frames&&!launches);
    myy_s31_source_control_poll();assert(source_seek_pending&&!wav_src.mp3_indexing&&wav_src.frames==4096&&!launches);
    myy_s31_source_control_poll();assert(!source_seek_pending&&wav_src.frames==4609&&launches==1);
    source_seek_pending=true;source_offset=4865;slice_mock=true;wav_src.flac=true;
    myy_s31_source_control_poll();assert(source_seek_pending&&wav_src.flac_slice_pending&&wav_src.frames==4609&&launches==1);
    myy_s31_source_control_poll();assert(!source_seek_pending&&!wav_src.flac_slice_pending&&wav_src.frames==4865&&launches==2);
    source_seek_pending=true;source_offset=5000;seek_fail=true;myy_s31_source_control_poll();assert(!source_seek_pending&&!wav_src.live&&source_result==3&&launches==2);
    puts("PASS actual compressed preroll control: bounded chunks, exact final partial, volume and pause, I/O failure no launch");
    puts("PASS actual live volume controller: coalescing, reserve defer, no hold, zero, paused, EOF, clamp, fatal DAC failure");
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 -I kernel "$T/check.c" -o "$T/check"
"$T/check"
