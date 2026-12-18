#!/bin/sh
# Exercise the actual DAC clock-wait foreground loop with instrumented mocks.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/test.c" <<'C'
#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
static bool wav_mode=true,wav_prefix=true,wav_eof=false;
static unsigned stream_state=1,irq_fault,stream_last_progress,stream_deadline=3200000;
static struct {bool hold;} source_ctl;
static struct {uint32_t completed;} stream_ring;
static uint32_t cycles,produced,polled,feeds,pending,errors;
static uint32_t cyc(void){return cycles;}
static void pcm_produce(void){cycles+=32000u;produced++;stream_ring.completed++;stream_last_progress=cycles;}
static void myy_rwdt_feed(void){feeds++;}
static unsigned myy_sd_resident_async_poll(void){polled++; if(errors)return 2; if(pending)pending--;return pending?1:0;}
#define RAW 0
#define MYY_I2S_ERR_MASK 0xff
#define I2S_INT_RAW_REG(x) 1
#define I2S_TX_HUNG_INT_RAW 1
#define REG_READ(x) 0u
C
sed -n '/^bool myy_s31_wav_clock_check(unsigned ms){/,/^}/p' ports/s31/i2s_probe.c >> "$T/test.c"
cat >> "$T/test.c" <<'C'
int main(void){
    pending=3;assert(myy_s31_wav_clock_check(176));assert(!pending&&polled==produced&&feeds==produced);
    assert(cycles>=176u*320000u); /* no reduction in DAC wait */
    unsigned before=polled;pending=1;assert(myy_s31_wav_clock_check(0)&&polled==before+1&&!pending);
    wav_prefix=false;assert(!myy_s31_wav_clock_check(0));wav_eof=true;assert(myy_s31_wav_clock_check(0));
    wav_eof=false;source_ctl.hold=true;assert(myy_s31_wav_clock_check(12));
    errors=1;assert(myy_s31_wav_clock_check(12)); /* storage error is latched in the real coordinator; not a reason to skip DAC safe wait */
    irq_fault=1;assert(!myy_s31_wav_clock_check(12));irq_fault=0;
    stream_state=2;assert(!myy_s31_wav_clock_check(0));
    puts("PASS actual clock wait: pending SD polling, silence guards, wait duration, storage error does not bypass DAC safety, IRQ failure stops");
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -fsanitize=undefined -O2 "$T/test.c" -o "$T/check"
"$T/check"
