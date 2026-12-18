#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<'C'
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
#define ST_HIRES_LINES 8u
#define esp_rom_printf(...) ((void)0)
typedef struct {bool online;} fake_service;
static fake_service st;
static struct {unsigned handle;fake_service *service;struct {unsigned bits;} info;} wav_src={.service=&st};
static unsigned hires_prefill,source_result,submitted,drained,available,fail_at;
static bool wav_hires_pipeline,wav_mode,submit_fault,async_ready,wide_ready,closed;
static bool myy_sd_resident_hires_prefetch(unsigned h){
 (void)h;
 if(submitted==available){if(submit_fault)async_ready=false;return false;}
 submitted++;return true;
}
static bool myy_sd_resident_async_drain(void){drained++;return drained!=fail_at;}
static bool myy_sd_resident_async_can_start(void){return async_ready;}
static bool myy_sd_resident_flac32_ready(void){return wide_ready;}
static void myy_wav_close(void *s){assert(s==&wav_src);closed=true;}
static bool prefill(void){
C
sed -n '/^            bool prefill_ok=true;/,/^            if(!prefill_ok){/p' ports/s31/i2s_probe.c >> "$T/t.c"
cat >> "$T/t.c" <<'C'
return true;}
int main(void){
 unsigned count=0;
 for(unsigned n=0;n<=8;n++)for(unsigned fail=0;fail<=9;fail++)
 for(unsigned mask=0;mask<16;mask++){
   submitted=drained=hires_prefill=source_result=0;available=n;fail_at=fail;
   submit_fault=!!(mask&1);st.online=!!(mask&2);wide_ready=!!(mask&4);
   wav_src.info.bits=mask&8?32:24;async_ready=true;closed=false;wav_hires_pipeline=wav_mode=true;
   bool drain_fail=fail>0&&fail<=n;
   bool expected=!drain_fail&&st.online&&!(submit_fault&&n<8)&&
      (wav_src.info.bits!=32||wide_ready);
   assert(prefill()==expected);
   assert(hires_prefill==(drain_fail?fail-1:n));
   assert(closed==!expected&&wav_mode==expected&&wav_hires_pipeline==expected);
   assert(source_result==(expected?0:3));count++;
 }
 printf("PASS %u mocked prefill combinations (actual source branch): EOF/cache-full, SD submit/drain failures, wide gate loss, completed counter\n",count);
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 "$T/t.c" -o "$T/t"; "$T/t"
