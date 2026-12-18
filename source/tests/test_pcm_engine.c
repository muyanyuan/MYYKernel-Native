#include <assert.h>
#include <stdio.h>
#include "pcm_engine.h"
static uint32_t table[256],data[MYY_PCM_POOL][MYY_STREAM_WORDS],tags[MYY_PCM_POOL],crc[MYY_PCM_POOL];
static void fill(uint32_t n){
    unsigned i=MYY_PCM_INDEX(n);uint32_t c=~0u;
    for(unsigned w=0;w<MYY_STREAM_WORDS;w++){
        uint32_t v=myy_stream_word(n,w);data[i][w]=v;c=myy_pcm_crc_word(table,c,v);
    }
    tags[i]=n;crc[i]=~c;
}
static bool check(uint32_t n){unsigned i=MYY_PCM_INDEX(n);return tags[i]==n&&myy_pcm_crc_block(table,data[i])==crc[i];}
static void run(uint32_t base,unsigned steps){
    uint32_t done=base,ready=base,verified=base,desc[MYY_I2S_N];
    for(unsigned i=0;i<MYY_PCM_POOL;i++)fill(ready++);
    for(unsigned i=0;i<MYY_I2S_N;i++)desc[(base+i)%MYY_I2S_N]=base+i;
    for(unsigned n=0;n<steps;n++){
        uint32_t next=done+MYY_I2S_N;
        assert(desc[done%MYY_I2S_N]==done&&check(done));
        assert(myy_pcm_ready_for(ready,next)&&tags[MYY_PCM_INDEX(next)]==next);
        desc[done%MYY_I2S_N]=next;done++;
        if(n%19u==18u){while(myy_pcm_can_produce(ready,done)){
            uint32_t old=ready-MYY_PCM_POOL;
            assert(old==verified&&check(old));verified++;fill(ready++);
        }}
        assert((uint32_t)(ready-done)<=MYY_PCM_POOL);
    }
    while(verified!=done){assert(check(verified));verified++;}
}
int main(void){
    myy_pcm_crc_init(table);
    uint32_t c=~0u;c=myy_pcm_crc_word(table,c,0x34333231u);c=myy_pcm_crc_word(table,c,0x38373635u);
    c=table[(c^'9')&255u]^(c>>8);assert(~c==0xcbf43926u);
    for(unsigned b=16;b<=32;b+=8){
        uint32_t in[]={0,1,0xffffffffu,0x80000000u,0x89abcdefu,0x12345678u},out[6];
        uint32_t mask=b==32?~0u:(1u<<b)-1u;
        assert(myy_pcm_pack_stereo(out,in,3,b));
        for(unsigned i=0;i<6;i++)assert(myy_pcm_unslot(out[i],b)==(in[i]&mask));
        assert(!myy_pcm_pack_stereo(out,in,3,20));assert(!myy_pcm_pack_stereo(out,in,0,b));
    }
    run(0,50000);run(0xfffffff0u,10000);
    fill(0);data[0][127]^=1;assert(!check(0));fill(0);tags[0]=1;assert(!check(0));
    unsigned underrun=0;for(unsigned done=0;done<MYY_PCM_POOL;done++){
        if(!myy_pcm_ready_for(MYY_PCM_POOL,done+MYY_I2S_N)){assert(done==MYY_PCM_POOL-MYY_I2S_N);underrun++;break;}
    }
    assert(underrun==1);assert(!myy_pcm_ready_for(0,1));assert(!myy_pcm_ready_for(32,32));
    puts("PASS PCM pool: 60000 descriptor exchanges, wrap, burst refill, CRC32 reference and corruption, underrun, lossless 16/24/32 packing");
}
