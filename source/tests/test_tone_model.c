#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "tone_model.h"
typedef struct {uint32_t addr;uint8_t val;} entry;
typedef struct {entry e[20];unsigned n,ops,fail,checks,clock_fail,wait,unmutes;bool reset,no_pdn;unsigned pdn_reads;} sim;
static uint8_t get(sim*s,uint32_t reg){for(unsigned i=0;i<s->n;i++)if(s->e[i].addr==reg)return s->e[i].val;return 0;}
static void set(sim*s,uint32_t reg,uint8_t v){for(unsigned i=0;i<s->n;i++)if(s->e[i].addr==reg){s->e[i].val=v;return;}assert(s->n<20);s->e[s->n++]=(entry){reg,v};}
static bool read(void*c,uint32_t reg,uint8_t*v){sim*s=c;assert(!s->reset);if(++s->ops==s->fail)return false;if(reg==0x0f0000){
        *v=0;
        if((get(s,DAC_PWR)&0x50)==0x10 && !s->no_pdn && ++s->pdn_reads>=3u)*v=1;
    }else *v=get(s,reg);return true;}
static bool write(void*c,uint32_t reg,uint8_t v){sim*s=c;assert(!s->reset);if(++s->ops==s->fail)return false;
    if(reg==DAC_PWR&&v==0xb6&&get(s,DAC_PWR)==0xf6){assert(get(s,0x010010)==0x99&&get(s,0x080032)==0x20);}
    if(reg==DAC_PWR&&v==0xf6&&get(s,DAC_PWR)==0xb6)assert(s->pdn_reads>=3);
    if(reg==DAC_PWR&&!(v&DAC_PDN_HP)){assert(!(v&DAC_PDN_ASP));assert(get(s,DAC_MUTE)==0xef||get(s,DAC_MUTE)==0xec);}
    if(reg==DAC_PWR&&(v&DAC_PDN_HP)&&!(get(s,DAC_PWR)&DAC_PDN_HP)){assert(get(s,DAC_MUTE)==0xef);assert(s->wait>=162);}
    if(reg==DAC_MUTE&&v==0xec){assert(get(s,DAC_PWR)==0xa6);assert(get(s,DAC_VOL_A)>=88&&get(s,DAC_VOL_B)>=88);assert(s->checks>=3);s->unmutes++;}
    if(reg==DAC_VOL_A||reg==DAC_VOL_B)assert(v>=88);
    set(s,reg,v);return true;}
static void reset(void*c,bool low){sim*s=c;s->reset=low;}
static void delay(void*c,unsigned ms){((sim*)c)->wait+=ms;}
static bool clock_ok(void*c){sim*s=c;return ++s->checks!=s->clock_fail;}
static myy_dac_io init(sim*s){set(s,DAC_PWR,0xf6);set(s,DAC_MUTE,0xef);set(s,DAC_VOL_A,0xff);set(s,DAC_VOL_B,0xff);return (myy_dac_io){s,read,write,reset,delay};}
int main(void){
    int64_t sum=0;for(unsigned i=0;i<MYY_TONE_FRAMES;i++){int32_t v=(int32_t)myy_tone_sample(i);assert(v<=MYY_TONE_PEAK&&v>=-MYY_TONE_PEAK);assert(v==-(int32_t)myy_tone_sample(i+24));sum+=v;}assert(sum==0);
    assert(myy_tone_volume(0)==255&&myy_tone_volume(30)==88&&myy_tone_volume(999)==88);
    unsigned total=0,open_ops=0,close_ops=0;
    for(unsigned vol=1;vol<=30;vol++){sim s={0};myy_dac_io io=init(&s);myy_dac_report r;
        assert(myy_tone_open(io,&r,vol,clock_ok));assert(get(&s,DAC_PWR)==0xa6&&s.unmutes==1);open_ops=s.ops;
        assert(myy_tone_close(io,&r));assert(get(&s,DAC_PWR)==0xf6&&get(&s,DAC_MUTE)==0xef&&get(&s,DAC_VOL_A)==255&&get(&s,DAC_VOL_B)==255);
        close_ops=s.ops-open_ops;assert(!s.reset&&s.wait==172);}
    for(unsigned i=1;i<=open_ops+close_ops;i++){sim s={.fail=i};myy_dac_io io=init(&s);myy_dac_report r;
        bool ok=myy_tone_open(io,&r,15,clock_ok);if(ok)ok=myy_tone_close(io,&r);assert(!ok&&s.reset);total++;}
    for(unsigned i=1;i<=4;i++){sim s={.clock_fail=i};myy_dac_io io=init(&s);myy_dac_report r;
        assert(!myy_tone_open(io,&r,15,clock_ok));assert(s.reset&&!s.unmutes);}
    for(unsigned c=0;c<3;c++)for(unsigned w=0;w<MYY_TONE_FRAMES*2;w++){
        assert(myy_tone_word(w,c)==((c==2||c==(w&1))?myy_tone_sample(w/2):0));
        assert(myy_tone_word(w+MYY_TONE_FRAMES*2,c)==myy_tone_word(w,c));
    }
    assert(MYY_TONE_FRAMES%48==0&&MYY_TONE_BYTES==1536);
    assert(!myy_tone_confirm(false,10,0)&&myy_tone_confirm(true,10,0)&&!myy_tone_confirm(true,10001,0)&&myy_tone_confirm(true,10,UINT32_MAX-20));
    sim s={.no_pdn=true};myy_dac_io io=init(&s);myy_dac_report r;
    assert(myy_tone_open(io,&r,10,clock_ok));assert(!myy_tone_close(io,&r)&&s.reset&&get(&s,DAC_PWR)==0xb6);
    printf("PASS 1kHz channel isolation, exact 192-frame ring, arm timeout/wrap, PDN_DONE timeout reset\n");
    printf("PASS analog tone model: 30 volume levels, %u transport fault injections, 4 clock guard failures, zero-DC waveform, mute-before-HP-off\n",total);
}
