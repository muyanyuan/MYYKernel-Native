#ifndef MYY_IDLE_POLICY_H
#define MYY_IDLE_POLICY_H
#include <stdbool.h>
#include <stdint.h>
/* S31 SYSTIMER: 16 MHz verified by boot qualification; existing CPU 320 MHz.
 * Use equivalent wall cycles for the UI clock, not as a count of instructions.
 * The low 32 bits intentionally wrap like mcycle, every ~13.4 s. */
#define MYY_IDLE_TICK_US 1000u
#define MYY_IDLE_CPU_PER_US 320u
#define MYY_IDLE_FAST_CYCLES (8u*MYY_IDLE_CPU_PER_US)
#define MYY_IDLE_FAST_LIMIT 8u
#define MYY_IDLE_QUAL_CYCLES (4000u*MYY_IDLE_CPU_PER_US)
typedef struct {uint32_t last_wall,last_cpu,offset;bool ready,failed;} myy_idle_clock;
static inline uint32_t myy_idle_clock_step(myy_idle_clock *c,bool ok,uint64_t ticks,uint32_t cpu){
    if(c->failed)return cpu+c->offset;
    if(!ok){
        /* Sticky failover, never jump to a different epoch or try WFI again. */
        uint32_t wall=c->ready?c->last_wall+(uint32_t)(cpu-c->last_cpu):cpu;
        c->offset=wall-cpu;c->failed=true;return wall;
    }
    c->last_wall=(uint32_t)ticks*20u;c->last_cpu=cpu;c->ready=true;
    return c->last_wall;
}
static inline bool myy_idle_fast_failure(unsigned *streak,uint32_t elapsed,bool irq){
    if(!irq&&elapsed<MYY_IDLE_FAST_CYCLES){if(*streak<MYY_IDLE_FAST_LIMIT)++*streak;}
    else *streak=0;
    return *streak>=MYY_IDLE_FAST_LIMIT;
}
static inline bool myy_idle_elapsed(uint32_t start,uint32_t now,uint32_t us){
    return (uint32_t)(now-start)>=us*MYY_IDLE_CPU_PER_US;
}
/* 3 ten-bit permille values + valid bit, one atomic 32-bit publication. */
static inline uint32_t myy_idle_pack(unsigned w,unsigned c,unsigned b,bool ok){
    return (w&1023u)|((c&1023u)<<10)|((b&1023u)<<20)|((uint32_t)ok<<30)|UINT32_C(0x80000000);
}
static inline unsigned myy_idle_unpack(uint32_t p,unsigned field){return (p>>(10u*field))&1023u;}
static inline unsigned myy_idle_sample_valid(uint32_t p){return (p>>30)&1u;}
#endif
