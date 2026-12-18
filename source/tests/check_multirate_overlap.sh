#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#include "i2s_rates.h"
#define MYY_I2S_BYTES 2048u
#define MYY_I2S_FRAMES 256u
static unsigned normal_low_pass=31,normal_high_pass=15;
static bool running,owned,config_ok,apll_ok,restore_ok,sd_ok,stopped,ref_ok,rate_ok;
static unsigned requested_eof,selected,target,opens,closes,stops,reads,resets,overlap_eof,overlap_prev,overlap_seqerr;
static uint32_t overlap_first,overlap_last,overlap_raw,silence[512],overlap_poll_max,overlap_poll_limit;
static bool overlap_poll_seen;
static bool myy_s31_normal_rate_ok(unsigned rate){return rate_ok&&(rate==48000||rate==192000||rate==384000||rate==44100);}
static bool i2s_tx_stopped(void){return stopped&&!running;}
static bool ref_ready(void){return ref_ok;}
static bool select_stopped(unsigned rate){assert(!running);if(rate==48000&&!restore_ok)return false;selected=rate;return true;}
static bool apll_open(myy_apll_plan p){assert(!running&&!owned&&p.rate.hz==target);opens++;return owned=apll_ok;}
static void apll_close(void){if(owned){assert(!running);owned=false;closes++;}}
static bool config(myy_rate_plan p,bool high){assert(!running&&p.hz==target&&owned==high&&selected==target);return config_ok;}
static void stop(bool dma){(void)dma;running=false;stops++;}
static void dma_config(bool a,bool b){assert(!a&&!b&&!running);for(unsigned i=0;i<512;i++)silence[i]=0;}
#define route(a,b,c) ((void)0)
#define REG_SET_BIT(a,b) (running=true)
static bool overlap_checkpoint(void){assert(running);return true;}
static unsigned myy_i2s_rate(unsigned n,unsigned frames,uint32_t ticks){assert(n==requested_eof&&frames==256&&ticks==1);return target;}
static void myy_s31_dac_hold_reset(void){resets++;}
#define esp_rom_printf printf
static bool read_test(bool (*checkpoint)(void)){assert(running);assert(checkpoint());reads++;overlap_eof=requested_eof;overlap_last=1;return sd_ok;}
C
sed -n '/^static bool overlap_qualify(/,/^}/p; /^bool myy_s31_i2s_sd_overlap_qualify(/p' ports/s31/i2s_probe.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
static void reset(unsigned rate){target=rate;requested_eof=rate==384000?512:rate==192000?256:64;running=owned=false;config_ok=apll_ok=restore_ok=sd_ok=stopped=ref_ok=rate_ok=true;opens=closes=stops=reads=resets=0;normal_low_pass=31;normal_high_pass=15;selected=48000;}
int main(void){
    const unsigned rates[]={48000,192000,384000};
    for(unsigned i=0;i<3;i++){
        reset(rates[i]);assert(myy_s31_i2s_sd_overlap_qualify(target,read_test));assert(!running&&!owned&&selected==48000&&opens==!!i&&closes==!!i&&reads==1&&stops==1);
        reset(rates[i]);sd_ok=false;assert(!myy_s31_i2s_sd_overlap_qualify(target,read_test));assert(!running&&!owned&&selected==48000&&reads==1);
        reset(rates[i]);config_ok=false;assert(!myy_s31_i2s_sd_overlap_qualify(target,read_test));assert(!running&&!owned&&selected==48000&&reads==0);
        if(i){reset(rates[i]);restore_ok=false;assert(!myy_s31_i2s_sd_overlap_qualify(target,read_test));assert(!running&&!owned&&resets==1&&!normal_low_pass&&!normal_high_pass);
        reset(rates[i]);apll_ok=false;assert(!myy_s31_i2s_sd_overlap_qualify(target,read_test));assert(!running&&!owned&&reads==0&&selected==48000);}
        reset(rates[i]);stopped=false;assert(!myy_s31_i2s_sd_overlap_qualify(target,read_test)&&!reads&&!opens);
    }
    reset(384000);requested_eof=512;assert(overlap_qualify(target,read_test,true)&&!running&&!owned&&selected==48000);
    reset(384000);requested_eof=512;sd_ok=false;assert(!overlap_qualify(target,read_test,true)&&!running&&!owned&&selected==48000);
    reset(384000);requested_eof=511;assert(!overlap_qualify(target,read_test,true)&&!running&&!owned&&selected==48000);
    reset(384000);requested_eof=511;assert(!myy_s31_i2s_sd_overlap_qualify(target,read_test));
    reset(192000);requested_eof=255;assert(!myy_s31_i2s_sd_overlap_qualify(target,read_test));
    reset(48000);requested_eof=63;assert(!myy_s31_i2s_sd_overlap_qualify(target,read_test));
    reset(44100);assert(!myy_s31_i2s_sd_overlap_qualify(target,read_test)&&!reads&&!opens);
    puts("PASS 23 multirate overlap ownership / error / restore scenarios (mock MMIO)");
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 "$T/check.c" -o "$T/check"
"$T/check"
