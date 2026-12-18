#include <assert.h>
#include <stdio.h>
#include "dac_rate.h"
typedef struct { unsigned op,fail,corrupt,writes,resets; uint8_t rate,pwr,mute,va,vb,mclk,len,asp,frame; } sim;
static sim fresh(void){return (sim){.rate=2,.pwr=0xf6,.mute=0xef,.va=255,.vb=255,.len=4,.asp=12,.frame=10};}
static bool read(void *ctx,uint32_t reg,uint8_t *v){
    sim *s=ctx;
    if(++s->op==s->fail)return false;
    switch(reg){
        case DAC_RATE_REG:*v=s->rate;break;
        case DAC_PWR:*v=s->pwr;break;
        case DAC_MUTE:*v=s->mute;break;
        case DAC_VOL_A:*v=s->va;break;
        case DAC_VOL_B:*v=s->vb;break;
        case 0x010006:*v=s->mclk;break;
        case 0x01000c:*v=s->len;break;
        case 0x040018:*v=s->asp;break;
        case 0x040019:*v=s->frame;break;
        default:assert(0);
    }
    if(s->op==s->corrupt)*v^=0xffu;
    return true;
}
static bool write(void *ctx,uint32_t reg,uint8_t v){
    sim *s=ctx;
    assert(reg==DAC_RATE_REG&&v<=8&&s->pwr==0xf6&&s->mute==0xef&&s->va==255&&s->vb==255);
    if(++s->op==s->fail)return false;
    s->rate=v;s->writes++;return true;
}
static void reset(void *ctx,bool low){sim *s=ctx;assert(low);s->resets++;}
static void delay(void *ctx,unsigned ms){(void)ctx;(void)ms;assert(0);}
static bool run(sim *s,unsigned hz,myy_dac_report *r){
    myy_dac_io io={s,read,write,reset,delay};return myy_dac_rate_select(io,r,hz);
}
int main(void){
    unsigned rates[]={32000,44100,48000,88200,96000,176400,192000,352800,384000};
    unsigned transitions=0,faults=0,corrupts=0,guards=0;
    myy_dac_report r;
    for(unsigned from=0;from<9;from++)for(unsigned to=0;to<9;to++){
        sim s=fresh();s.rate=from;
        assert(run(&s,rates[to],&r)&&r.ready&&r.rate==to&&s.rate==to&&s.writes==1&&!s.resets);
        transitions++;
        unsigned n=s.op;
        for(unsigned i=1;i<=n;i++){
            sim f=fresh();f.rate=from;f.fail=i;
            assert(!run(&f,rates[to],&r)&&!r.ready&&f.resets==1);
            faults++;
            if(i==9)continue; /* write operation has no read value to corrupt */
            f=fresh();f.rate=from;f.corrupt=i;
            assert(!run(&f,rates[to],&r)&&!r.ready&&f.resets==1);corrupts++;
        }
    }
    for(unsigned i=0;i<8;i++){
        sim s=fresh();
        switch(i){case 0:s.pwr=0xa6;break;case 1:s.mute=0xec;break;
        case 2:s.va=0;break;case 3:s.vb=0;break;case 4:s.mclk=1;break;
        case 5:s.len=5;break;case 6:s.asp=0x1c;break;case 7:s.frame=0;break;}
        assert(!run(&s,48000,&r)&&!s.writes&&s.resets==1);guards++;
    }
    sim s=fresh();assert(!run(&s,22050,&r)&&!s.op&&!s.writes&&!s.resets);
    printf("PASS DAC rate: %u transitions, %u transport faults, %u read corruptions, %u unsafe state guards; invalid rate rejected\n",transitions,faults,corrupts,guards);
}
