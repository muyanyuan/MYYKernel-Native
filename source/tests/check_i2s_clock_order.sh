#!/bin/sh
# Test the actual native register-write order and bounded qualification control
# without accessing MMIO. Does not simulate analog clock silicon.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include "i2s_rates.h"
enum {N=1,YN,Y,Z,X};
#define HP_SYS_CLKRST_REG_I2S1_TX_DIV_N N
#define HP_SYS_CLKRST_REG_I2S1_TX_DIV_YN1 YN
#define HP_SYS_CLKRST_REG_I2S1_TX_DIV_Y Y
#define HP_SYS_CLKRST_REG_I2S1_TX_DIV_Z Z
#define HP_SYS_CLKRST_REG_I2S1_TX_DIV_X X
static unsigned fields[16],values[16],writes,waits;
static void record(unsigned field,unsigned val){assert(writes<16);fields[writes]=field;values[writes++]=val;}
#define REG_SET_FIELD(r,f,v) record(f,v)
#define REG_SET_BIT(r,f) record(f,1)
#define REG_CLR_BIT(r,f) record(f,0)
#define FENCE() ((void)0)
static void apll_settle(unsigned us){assert(us==10||us==1000);waits++;}
C
sed -n '/^static void i2s_program_divider(/,/^}/p' ports/s31/i2s_probe.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
static bool stopped=true,allow_open=true,owned;
static unsigned opens,closes,probes,pass_at,feeds,expected_rate;
static void myy_rwdt_feed(void){feeds++;}
static bool i2s_tx_stopped(void){return stopped;}
static bool apll_open(myy_apll_plan p){assert(!owned&&p.rate.hz==expected_rate);opens++;return owned=allow_open;}
static void apll_close(void){assert(owned);owned=false;closes++;}
static bool rate_probe(myy_rate_plan p,bool pattern,bool high,bool count_hw){assert(owned&&stopped&&pattern&&high&&count_hw&&p.hz==expected_rate);return ++probes==pass_at;}
#define esp_rom_printf printf
C
sed -n '/^static bool high_rate_qualify(/,/^}/p' ports/s31/i2s_probe.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
static void test_plan(myy_rate_plan p,bool high){
    myy_rate_div d=myy_rate_encode(p);writes=waits=0;i2s_program_divider(p,d,high);
    unsigned order[]={N,YN,Y,Z,X,YN,Z,Y,X,N};
    unsigned vals[]={2,0,1,0,0,d.yn1,d.z,d.y,d.x,p.n};
    assert(writes==10&&waits==(high?2u:0u));
    for(unsigned i=0;i<writes;i++){assert(fields[i]==order[i]&&values[i]==vals[i]);}
}
static void reset(void){opens=closes=probes=feeds=waits=0;owned=false;allow_open=stopped=true;}
int main(void){
    for(unsigned i=0;i<MYY_RATE_COUNT;i++)test_plan(myy_rates[i],false);
    for(unsigned i=0;i<MYY_HIGH_COUNT;i++){
        myy_apll_plan p=myy_high_rates[i];test_plan(p.rate,true);expected_rate=p.rate.hz;
        for(unsigned k=0;k<=3;k++){
            reset();pass_at=k;assert(high_rate_qualify(p)==(k!=0));unsigned n=k?k:3;
            assert(opens==n&&closes==n&&probes==n&&feeds==n&&waits==n-1&&!owned);
        }
        reset();allow_open=false;assert(!high_rate_qualify(p)&&opens==1&&closes==0&&probes==0&&waits==0&&!owned);
        reset();stopped=false;assert(!high_rate_qualify(p)&&opens==0&&probes==0&&closes==0);
        assert(!myy_rate_match(p.rate.hz/2,p.rate.hz,20));
    }
    puts("PASS 9 divider plans, 24 retry/ownership scenarios, strict half-rate rejection; mock only");
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 "$T/check.c" -o "$T/check"
"$T/check"
