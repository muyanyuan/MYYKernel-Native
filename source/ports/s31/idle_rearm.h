#ifndef MYY_IDLE_REARM_H
#define MYY_IDLE_REARM_H
#include <stdbool.h>
#include <stdint.h>
#define MYY_REARM_MIN_ISR 3u
typedef struct {
    unsigned route,raw,status,pending,isr_count,ipi_count,isr_span_cycles,clock_failed;
    uint32_t conf,target_conf,ena,raw_reg,status_reg,clic,map,mstatus,mie_on,mintthresh,mintstatus,mtvec,mtvt;
} myy_timer_diag;
/* IPI is independently qualified; periodic timer is mandatory for WFI. */
static inline unsigned myy_rearm_stage(const myy_timer_diag *q){
    if(!q->route)return 1;
    if(!q->raw)return 2;
    if(!q->status)return 3;
    if(!q->pending)return 4;
    if(q->isr_count<MYY_REARM_MIN_ISR)return 5;
    if(q->isr_span_cycles<800u*320u)return 6;
    if(q->clock_failed)return 7;
    return 0;
}
static inline bool myy_rearm_pass(const myy_timer_diag *q){return myy_rearm_stage(q)==0;}
#endif
