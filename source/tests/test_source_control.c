#include <assert.h>
#include <stdio.h>
#include "source_control.h"
typedef struct {uint8_t pwr,mute,a,b;unsigned ops,fail;bool reset;} sim;
static uint8_t *reg(sim *s,uint32_t r){switch(r){case DAC_PWR:return &s->pwr;case DAC_MUTE:return &s->mute;case DAC_VOL_A:return &s->a;case DAC_VOL_B:return &s->b;default:assert(0);return 0;}}
static bool rd(void *p,uint32_t r,uint8_t *v){sim*s=p;if(++s->ops==s->fail)return false;*v=*reg(s,r);return true;}
static bool wr(void *p,uint32_t r,uint8_t v){sim*s=p;if(++s->ops==s->fail)return false;assert(r==DAC_VOL_A&&s->mute==0xec&&v>=88u);*reg(s,r)=v;return true;}
static void reset(void*p,bool v){((sim*)p)->reset=v;}
static myy_dac_io io(sim*s){return (myy_dac_io){s,rd,wr,reset,0};}
int main(void){
    myy_source_control c;myy_source_init(&c);assert(c.volume==1&&c.applied==1&&!c.hold);
    c.paused=true;myy_source_hold(&c,UINT32_MAX-3,false);assert(c.hold&&!myy_source_drained(&c,UINT32_MAX-4));assert(myy_source_drained(&c,UINT32_MAX-3)&&myy_source_drained(&c,4));
    c.volume=6;myy_source_hold(&c,4,true);assert(c.boundary==UINT32_MAX-3);c.paused=false;myy_source_hold(&c,4,true);assert(!c.hold);c.applied=6;myy_source_hold(&c,5,true);assert(!c.hold);
    assert(!myy_source_analog_allowed(48000,false,false,false,true));assert(myy_source_analog_allowed(48000,false,false,true,true));assert(!myy_source_analog_allowed(48000,false,false,true,false));
    const unsigned rates[]={32000,44100,48000,88200,96000,176400,192000,384000};
    for(unsigned i=0;i<8;i++){assert(myy_source_analog_allowed(rates[i],true,false,false,false)==(i<3));assert(myy_source_analog_allowed(rates[i],true,true,false,false)==(i<7));assert(!myy_source_analog_allowed(rates[i],false,true,false,false));}
    assert(myy_source_volume_ready(12,0,48000)&&!myy_source_volume_ready(11,0,48000));
    assert(myy_source_volume_ready(23,0,192000)&&!myy_source_volume_ready(22,0,192000));
    assert(myy_source_volume_ready(9,UINT32_MAX-2,48000)&&!myy_source_volume_ready(33,0,48000));
    unsigned count=0;
    for(unsigned v=0;v<32;v++){sim s={.pwr=0xa6,.mute=0xec,.a=106,.b=106};myy_dac_report r;assert(myy_source_dac_volume(io(&s),&r,v));assert(s.a==myy_tone_volume(v)&&s.b==106&&s.mute==0xec&&!s.reset);
        for(unsigned k=1;k<=s.ops;k++){sim f={.pwr=0xa6,.mute=0xec,.a=106,.b=106,.fail=k};assert(!myy_source_dac_volume(io(&f),&r,v)&&f.reset);count++;}}
    sim s={.pwr=0xf6};myy_dac_report r;assert(!myy_source_dac_volume(io(&s),&r,3)&&s.reset);
    sim bad={.pwr=0xa6,.mute=0xef,.a=106,.b=106};assert(!myy_source_dac_volume(io(&bad),&r,3)&&bad.reset&&bad.a==106);
    sim zero={.pwr=0xa6,.mute=0xec,.a=106,.b=106};assert(myy_source_dac_volume(io(&zero),&r,0)&&zero.a==255);assert(myy_source_dac_volume(io(&zero),&r,1)&&zero.a==106&&zero.mute==0xec);
    printf("PASS pause-only hold/wrap, PCM reserve, rate gates, live linked stereo volume (32 levels, %u fault injections), zero restore, invalid power/mode reset\n",count);
}
