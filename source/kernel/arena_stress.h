#ifndef MYY_ARENA_STRESS_H
#define MYY_ARENA_STRESS_H
#include "arena.h"
/* Boot-only, serial owner, empty arena. Bounded footprint and work; never
 * called from IRQ or during PCM streaming. No expected allocation failures. */
typedef struct {unsigned ops,checks,peak,code;} mya_stress_result;
static inline uint32_t mya_stress_rng(uint32_t *s){*s^=*s<<13;*s^=*s>>17;*s^=*s<<5;return *s;}
static inline unsigned char mya_stress_byte(unsigned slot,uint32_t tag,unsigned i){return (unsigned char)(tag^(slot*29u)^(i*17u)^(i>>8));}
static inline bool mya_stress(mya_arena *a,unsigned rounds,void (*feed)(void),mya_stress_result *out){
    struct {mya_handle h;unsigned char *p;uint32_t n,tag;} live[12]={0};
    *out=(mya_stress_result){0};
    if(!a||a->capacity<32768u||a->live){out->code=1;return false;}
    uint32_t rng=0x294ed527u;
    for(unsigned t=0;t<rounds;t++){
        unsigned k=mya_stress_rng(&rng)%12u;
        if(live[k].p){
            for(unsigned j=0;j<live[k].n;j++){if(live[k].p[j]!=mya_stress_byte(k,live[k].tag,j)){out->code=2;return false;}out->checks++;}
            if(!mya_put(a,live[k].h)||mya_ptr(a,live[k].h)){out->code=3;return false;}
            live[k].p=0;
        }else{
            uint32_t n=1u+mya_stress_rng(&rng)%1536u,align=64u<<(mya_stress_rng(&rng)%4u);void *p;
            if(!mya_take(a,MYA_SYSTEM,n,align,&live[k].h,&p)){out->code=4;return false;}
            live[k].p=p;live[k].n=n;live[k].tag=mya_stress_rng(&rng);
            if((uintptr_t)p&(align-1u)){out->code=5;return false;}
            for(unsigned j=0;j<12;j++)if(j!=k&&live[j].p){uintptr_t x=(uintptr_t)p,y=(uintptr_t)live[j].p;if(x<y+live[j].n&&y<x+n){out->code=6;return false;}}
            for(unsigned j=0;j<n;j++)live[k].p[j]=mya_stress_byte(k,live[k].tag,j);
        }
        uint32_t sum=0;unsigned count=0;
        for(unsigned j=0;j<12;j++)if(live[j].p){sum+=(live[j].n+63u)&~63u;count++;}
        if(a->used!=sum||a->live!=count){out->code=7;return false;}
        if(sum>out->peak)out->peak=sum;
        out->ops++;
        if(feed&&(t&31u)==0)feed();
    }
    for(unsigned k=0;k<12;k++)if(live[k].p){
        for(unsigned j=0;j<live[k].n;j++){if(live[k].p[j]!=mya_stress_byte(k,live[k].tag,j)){out->code=8;return false;}out->checks++;}
        if(!mya_put(a,live[k].h)){out->code=9;return false;}
    }
    mya_stats s=mya_get_stats(a);
    if(s.live||s.used||s.largest!=a->capacity){out->code=10;return false;}
    return true;
}
#endif
