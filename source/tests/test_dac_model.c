#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "dac_model.h"
typedef struct {uint32_t reg;uint8_t val;} entry;
typedef struct {
    entry e[64];unsigned n,ops,fail_at,corrupt_at,reset_count,delays,writes;
    bool reset_low,bad_write,wrong_id,unsafe_pwr;
} sim;
static uint8_t get(sim *s,uint32_t reg){
    for(unsigned i=0;i<s->n;i++)if(s->e[i].reg==reg)return s->e[i].val;
    return 0;
}
static void set(sim *s,uint32_t reg,uint8_t v){
    for(unsigned i=0;i<s->n;i++)if(s->e[i].reg==reg){s->e[i].val=v;return;}
    assert(s->n<64);s->e[s->n++]=(entry){reg,v};
}
static void reset(void *ctx,bool low){
    sim*s=ctx;s->reset_low=low;s->reset_count++;
    if(low){s->n=0;set(s,0x010000,s->wrong_id?0x42:0x43);set(s,0x010001,0x13);set(s,0x010002,0x10);
        set(s,DAC_PWR,s->unsafe_pwr?0xee:0xfe);}
}
static void delay(void *ctx,unsigned ms){sim*s=ctx;s->delays+=ms;}
static bool read(void *ctx,uint32_t reg,uint8_t *v){
    sim*s=ctx;assert(!s->reset_low);if(++s->ops==s->fail_at)return false;
    *v=get(s,reg);
    if(s->ops==s->corrupt_at)*v^=0xffu;
    return true;
}
static bool write(void *ctx,uint32_t reg,uint8_t v){
    sim*s=ctx;assert(!s->reset_low);if(++s->ops==s->fail_at)return false;
    s->writes++;
    if((reg==DAC_PWR&&(v&DAC_PDN_GUARD)!=DAC_PDN_GUARD)||
       (reg==DAC_MUTE&&(v&3u)!=3u)||
       ((reg==DAC_VOL_A||reg==DAC_VOL_B)&&v!=0xff)||
       reg==0x080000||reg==0x0b0000)s->bad_write=true;
    set(s,reg,v);return true;
}
static bool run(sim*s,myy_dac_report*r){myy_dac_io io={s,read,write,reset,delay};return myy_dac_init(io,r);}
int main(void){
    uint8_t b[4];myy_dac_map(0x090003,b);assert(b[0]==9&&b[1]==0&&b[2]==3&&b[3]==0);
    for(uint32_t i=0;i<0x1000000u;i+=997u){myy_dac_map(i,b);assert((((uint32_t)b[0]<<16)|((uint32_t)b[1]<<8)|b[2])==i&&b[3]==0);}
    sim s={0};myy_dac_report r;assert(run(&s,&r));unsigned ops=s.ops;
    assert(r.ready&&r.stage==DAC_READY&&r.pwr==0xf6&&r.mute==0xef&&r.va==0xff&&r.vb==0xff);
    assert(!s.reset_low&&!s.bad_write&&s.delays==26&&s.reset_count==2);
    assert(r.reads+r.writes==ops);
    unsigned faults=0;
    for(unsigned i=1;i<=ops;i++){
        sim f={.fail_at=i};assert(!run(&f,&r));
        assert(f.reset_low&&!f.bad_write&&!r.ready&&f.ops==i);faults++;
    }
    unsigned corrupt=0;
    for(unsigned i=1;i<=ops;i++){
        sim f={.corrupt_at=i};bool ok=run(&f,&r);
        assert(!f.bad_write);
        if(!ok){assert(f.reset_low&&!r.ready);corrupt++;}
        else assert(r.pwr==0xf6&&r.mute==0xef&&r.va==0xff&&r.vb==0xff);
    }
    sim wrong={.wrong_id=true};assert(!run(&wrong,&r)&&wrong.writes==0&&wrong.reset_low&&r.stage==DAC_ID);
    sim unsafe={.unsafe_pwr=true};assert(!run(&unsafe,&r)&&unsafe.writes==0&&unsafe.reset_low&&r.stage==DAC_OFF_CHECK);
    printf("PASS DAC control model: %u bus operations, %u injected transport failures, %u detected read corruptions, identity/power guards, MAP framing\n",ops,faults,corrupt);
}
