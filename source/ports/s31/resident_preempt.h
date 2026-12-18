#ifndef MYY_RESIDENT_PREEMPT_H
#define MYY_RESIDENT_PREEMPT_H
#include "s31_context.h"
#include <stdbool.h>
/* A bounded qualification scheduler, not a replacement for nt_sched.
 * One root interrupt launches task 0, then eight real timer interrupts
 * alternate A/B and finally restore the interrupted root. */
#define MYY_RP_SLICES 8u
#define MYY_RP_ROOT 2u
#define MYY_RP_QUANTUM_US 1000u
#define MYY_RP_TIMEOUT_CYCLES 6400000u
/* Keep offsets in sync with resident_preempt_worker.S. */
typedef struct {volatile uint32_t loops,error,start;} myy_rp_worker;
_Static_assert(offsetof(myy_rp_worker,start)==8,"worker ABI");
typedef struct {
    nk_frame *root,*task[2];
    unsigned current,slices,visits[2],switches,error;
    uint32_t prev[2];
} myy_rp_schedule;
static inline void myy_rp_init(myy_rp_schedule *s){*s=(myy_rp_schedule){.current=MYY_RP_ROOT};}
/* Called only from timer ISR, MIE off. Inputs are live interrupted frames. */
static inline unsigned myy_rp_tick(myy_rp_schedule *s,nk_frame *f,const myy_rp_worker *w){
    if(!s->root){s->root=f;s->current=0;return 0;}
    unsigned id=s->current;
    if(id>=2){s->error=1;return MYY_RP_ROOT;}
    s->task[id]=f;s->visits[id]++;s->slices++;
    if(w[id].error||w[id].loops==s->prev[id])s->error=2;
    s->prev[id]=w[id].loops;
    if(s->error||s->slices>=MYY_RP_SLICES){s->current=MYY_RP_ROOT;return MYY_RP_ROOT;}
    s->current=id^1u;s->switches++;return s->current;
}
#endif
