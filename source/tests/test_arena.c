#include "arena.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static _Alignas(4096) unsigned char mem[65536],ext[2097152];
static uint32_t rnd=1234567;
static uint32_t rand32(void){rnd^=rnd<<13;rnd^=rnd>>17;rnd^=rnd<<5;return rnd;}
static void exercise(unsigned char *base,uint32_t size){
    mya_arena a;assert(mya_init(&a,base,size));
    assert(mya_get_stats(&a).largest==size);
    assert(mya_set_quota(&a,MYA_APP,4096));
    mya_handle h[MYA_SLOTS],old;void *p[MYA_SLOTS];
    assert(!mya_take(&a,MYA_APP,4097,64,&h[0],&p[0]));
    assert(!mya_take(&a,MYA_SYSTEM,UINT32_MAX,64,&h[0],&p[0]));
    assert(!mya_take(&a,MYA_SYSTEM,1,63,&h[0],&p[0]));
    assert(mya_take(&a,MYA_APP,4096,4096,&h[0],&p[0]));
    assert(!mya_set_quota(&a,MYA_APP,64));
    assert(!mya_take(&a,MYA_APP,1,64,&h[1],&p[1]));
    assert(mya_put(&a,h[0]));old=h[0];
    assert(!mya_put(&a,old));
    assert(mya_take(&a,MYA_SYSTEM,64,64,&h[0],&p[0]));assert(!mya_ptr(&a,old));assert(mya_put(&a,h[0]));
    for(unsigned i=0;i<MYA_SLOTS;i++)assert(mya_take(&a,MYA_SYSTEM,64,64,&h[i],&p[i]));
    assert(mya_get_stats(&a).largest==0);
    for(unsigned i=0;i<MYA_SLOTS;i++)assert(mya_put(&a,h[i]));
    for(unsigned i=0;i<4;i++)assert(mya_take(&a,MYA_SYSTEM,size/4,64,&h[i],&p[i]));
    assert(mya_put(&a,h[0])&&mya_put(&a,h[2]));
    assert(mya_get_stats(&a).free==size/2&&mya_get_stats(&a).largest==size/4);
    assert(!mya_take(&a,MYA_SYSTEM,size/2,64,&h[4],&p[4]));
    assert(mya_put(&a,h[1])&&mya_put(&a,h[3]));
    assert(mya_get_stats(&a).largest==size);
    unsigned live[MYA_SLOTS]={0},length[MYA_SLOTS]={0};
    for(unsigned t=0;t<50000;t++){
        unsigned i=rand32()%MYA_SLOTS;
        if(live[i]){
            unsigned char *v=p[i];assert(mya_ptr(&a,h[i])==p[i]);
            for(unsigned j=0;j<length[i];j++)assert(v[j]==(unsigned char)(i+1));
            assert(mya_put(&a,h[i]));assert(!mya_ptr(&a,h[i]));live[i]=0;
        }else{
            uint32_t n=1+rand32()%8192,align=1u<<(6+rand32()%7);
            if(mya_take(&a,MYA_SYSTEM,n,align,&h[i],&p[i])){
                assert(!((uintptr_t)p[i]&(align-1u)));length[i]=n;live[i]=1;
                for(unsigned j=0;j<MYA_SLOTS;j++)if(j!=i&&live[j]){
                    uintptr_t x=(uintptr_t)p[i],y=(uintptr_t)p[j];assert(x+n<=y||y+length[j]<=x);
                }
                memset(p[i],i+1,n);
            }
        }
        uint32_t sum=0;for(unsigned j=0;j<MYA_SLOTS;j++)if(live[j])sum+=(length[j]+63)&~63u;
        assert(a.used==sum);mya_stats s=mya_get_stats(&a);assert(s.used+s.free==size&&s.largest<=s.free);
    }
    for(unsigned i=0;i<MYA_SLOTS;i++)if(live[i])assert(mya_put(&a,h[i]));
    assert(mya_get_stats(&a).largest==size&&a.live==0);
}
int main(void){exercise(mem,sizeof mem);exercise(ext,sizeof ext);puts("PASS native arenas: 100000 randomized allocation operations, payload integrity, alignment, quotas, fragmentation/coalescing, stale handles, metadata exhaustion");}
