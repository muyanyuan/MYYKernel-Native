#!/bin/sh
# Actual wait hook and resident wrapper, board MMIO / ROM calls mocked.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <assert.h>
#include <stdio.h>
#include "sd_resident.h"
#define MYY_SD_RESIDENT 1
#define MYY_SD_AUDIO_OVERLAP 1
static sd_host h;static sd_card c;
static bool resident_eligible=true,resident_attempted;
static bool (*storage_wait_hook)(void);
static unsigned storage_dma_wait_audio,raw,delays,feeds,called,steps;
static bool pending,verified;
static uint32_t readreg(void *p,unsigned r){(void)p;assert(r==SH_RINTSTS);return raw;}
static void esp_rom_delay_us(uint32_t n){assert(n);delays++;}
static void myy_rwdt_feed(void){feeds++;}
static void enable(void){}
extern int esp_rom_printf(const char *,...);
static void disable(void){}
static void card_delay(void *p,unsigned n){(void)p;(void)n;}
C
sed -n '/^static void wait_us(/,/^static void card_delay(/p' ports/s31/sd_probe.c | sed '$d' >> "$T/check.c"
sed -n '/^static bool resident_reset(/,$p' ports/s31/sd_probe.c | sed '$d' >> "$T/check.c"
cat >> "$T/check.c" <<'C'
bool sh_reset(sd_host *x){(void)x;return true;}
sd_result sd_init(sd_card *x,sd_bus b){(void)x;(void)b;return SD_OK;}
sd_result sh_command(void *p,unsigned i,uint32_t a,sd_resp t,uint32_t r[4],uint8_t *out){(void)p;(void)i;(void)a;(void)t;(void)r;(void)out;return SD_OK;}
bool sh_clock(void *p,unsigned d){(void)p;(void)d;return true;}
int esp_rom_printf(const char *f,...){(void)f;return 0;}
bool myy_sd_resident_attach(sd_card *x,bool (*reset)(sd_card *),void (*off)(void)){(void)off;pending=reset(x);return pending;}
bool myy_sd_resident_pending(void){return pending;}
static bool checkpoint(void){called++;return true;}
void myy_sd_resident_step_mode(bool concurrent,bool (*cp)(void)){
    assert(concurrent&&cp==checkpoint&&storage_wait_hook==cp);steps++;
    h.phase=5;h.cmdword=18;raw=0;wait_us(0,10);assert(storage_dma_wait_audio==1);
    raw=1u<<3;wait_us(0,10);assert(storage_dma_wait_audio==1);
    h.phase=4;raw=0;wait_us(0,10);assert(storage_dma_wait_audio==1);
    h.phase=5;h.cmdword=13;wait_us(0,10);assert(storage_dma_wait_audio==1);
    pending=false;verified=true;
}
void myy_sd_resident_step(void){assert(!"legacy step unexpected");}
void myy_sd_resident_report(void){}
void myy_sd_resident_abort(void){pending=verified=false;}
st_service *myy_sd_resident_service(void){static st_service s;return verified?&s:0;}
int main(void){
    assert(myy_s31_storage_prepare());assert(!myy_s31_storage_overlap_step(checkpoint));
    assert(called==6&&steps==1&&delays==4&&myy_s31_storage_dma_wait_audio()==1&&myy_s31_storage_verified());
    assert(!storage_wait_hook);wait_us(0,10);assert(called==6);
    myy_s31_storage_abort();assert(!myy_s31_storage_verified());assert(!myy_s31_storage_overlap_step(checkpoint));
    puts("PASS actual S31 wait adapter: hook lifetime, data-wait-only counts, completed/nondata exclusion, abort");
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 "$T/check.c" -o "$T/check"
"$T/check"
