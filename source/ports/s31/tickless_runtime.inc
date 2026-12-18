/* Included after idle_qualify. All alarm operations are foreground-only,
 * local MIE off. Only the shared CONF/ENA register RMWs need a cross-hart
 * lock; no ISR takes it and it is never held across WFI or an IRQ wait. */
#if MYY_RESIDENT_TICKLESS
#include "tickless_policy.h"
static atomic_flag tickless_reg_lock=ATOMIC_FLAG_INIT;
static bool tickless_lock(void){
    for(unsigned n=0;n<100000u;n++)if(!atomic_flag_test_and_set_explicit(&tickless_reg_lock,memory_order_acquire))return true;
    return false;
}
static void tickless_unlock(void){BARRIER();atomic_flag_clear_explicit(&tickless_reg_lock,memory_order_release);}
static uint32_t tickless_work(unsigned h){return h?SYSTIMER_TARGET1_WORK_EN:SYSTIMER_TARGET0_WORK_EN;}
static uint32_t tickless_reg(unsigned h){return h?SYSTIMER_TARGET1_CONF_REG:SYSTIMER_TARGET0_CONF_REG;}
static uint32_t tickless_unit(unsigned h){return h?SYSTIMER_TARGET1_TIMER_UNIT_SEL:0u;}
static void tickless_load(unsigned h){REG_WRITE(h?SYSTIMER_COMP1_LOAD_REG:SYSTIMER_COMP0_LOAD_REG,h?SYSTIMER_TIMER_COMP1_LOAD:SYSTIMER_TIMER_COMP0_LOAD);BARRIER();}
static bool tickless_stop(unsigned h){
    if(!tickless_lock())return false;
    REG_CLR_BIT(SYSTIMER_CONF_REG,tickless_work(h));REG_CLR_BIT(SYSTIMER_INT_ENA_REG,mask(h));
    REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));tickless_unlock();return true;
}
static bool tickless_program(unsigned h,uint32_t us,bool periodic){
    if(!tickless_lock())return false;
    REG_CLR_BIT(SYSTIMER_CONF_REG,tickless_work(h));REG_CLR_BIT(SYSTIMER_INT_ENA_REG,mask(h));
    REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
    uint32_t unit=tickless_unit(h),reg=tickless_reg(h);
    if(periodic){
        REG_WRITE(reg,unit|TICKS_PER_MS);tickless_load(h);
        REG_WRITE(reg,unit|(h?SYSTIMER_TARGET1_PERIOD_MODE:SYSTIMER_TARGET0_PERIOD_MODE)|TICKS_PER_MS);tickless_load(h);
    }else{
        uint64_t now;if(!snapshot(h,&now)){tickless_unlock();return false;}
        uint64_t target=myy_tickless_target(now,us);
        REG_WRITE(reg,unit);
        REG_WRITE(h?SYSTIMER_TARGET1_HI_REG:SYSTIMER_TARGET0_HI_REG,(uint32_t)(target>>32));
        REG_WRITE(h?SYSTIMER_TARGET1_LO_REG:SYSTIMER_TARGET0_LO_REG,(uint32_t)target);
        tickless_load(h);
    }
    REG_WRITE(SYSTIMER_INT_CLR_REG,mask(h));BARRIER();
    REG_SET_BIT(SYSTIMER_INT_ENA_REG,mask(h));REG_SET_BIT(SYSTIMER_CONF_REG,tickless_work(h));
    tickless_unlock();return true;
}
/* Called with MIE masked. Disable local lines before reprogramming. A failed
 * one-shot may return to the already qualified periodic path, never to WFI
 * with an unarmed alarm. */
static bool tickless_restore(unsigned h,myy_idle_hart *d){
    idle_line(TIMER_IRQ,0);idle_line(IPI_IRQ,0);
    atomic_store_explicit(&d->tick_armed,0,memory_order_relaxed);
    bool ok=tickless_program(h,0,true);
    if(ok&&!d->clock.failed){
        unsigned before=atomic_load_explicit(&d->timer,memory_order_relaxed);
        uint32_t start=CSR_READ(mcycle);
        idle_line(TIMER_IRQ,1);IRQ_ON();
        unsigned count=idle_wait_count(&d->timer,before,MYY_REARM_MIN_ISR);
        IRQ_OFF();idle_line(TIMER_IRQ,0);
        ok=count>=MYY_REARM_MIN_ISR&&(uint32_t)(CSR_READ(mcycle)-start)>=800u*MYY_IDLE_CPU_PER_US;
    }else ok=false;
    d->tick_state=2;atomic_store_explicit(&d->tick_published,2,memory_order_relaxed);
    atomic_fetch_add_explicit(&d->tick_fallback,1,memory_order_relaxed);
    if(!ok){d->qual=2;atomic_store_explicit(&d->qualified,2,memory_order_relaxed);}
    return ok;
}
static bool tickless_qualify(unsigned h,myy_idle_hart *d){
    unsigned before=atomic_load_explicit(&d->timer,memory_order_relaxed);
    uint32_t a=myy_s31_wall_cycles();
    idle_line(TIMER_IRQ,0);idle_line(IPI_IRQ,0);
    bool ok=tickless_program(h,1000,false);
    if(ok){
        atomic_store_explicit(&d->tick_armed,1,memory_order_relaxed);idle_line(TIMER_IRQ,1);
        IRQ_ON();unsigned count=idle_wait_count(&d->timer,before,1);IRQ_OFF();
        uint32_t span=myy_s31_wall_cycles()-a;
        /* An early stale alarm is not proof that a fresh target works. */
        ok=count==1u&&span>=800u*MYY_IDLE_CPU_PER_US&&!d->clock.failed;
    }
    idle_line(TIMER_IRQ,0);atomic_store_explicit(&d->tick_armed,0,memory_order_relaxed);
    if(ok)ok=tickless_stop(h);
    if(!ok){tickless_restore(h,d);return false;}
    d->tick_state=1;atomic_store_explicit(&d->tick_published,1,memory_order_release);
    return true;
}
/* true means handled (including a safe return to inspect mailbox after
 * spurious wake); false means use old periodic path, with MIE still off. */
static bool tickless_wait(unsigned h,myy_idle_hart *d,uint32_t us,bool early,uint32_t cap){
    if(d->tick_state==2)return false;
    if(!d->tick_state){
        if(!tickless_qualify(h,d))return false;
        /* Initial qualification can consume time; let render inspect its
         * durable mailbox before attempting a long wait. */
        if(early)return true;
    }
    uint32_t wait=myy_tickless_wait_us(us,early,d->diag.ipi_count!=0);
    if(early&&cap&&wait>cap)wait=cap<MYY_TICKLESS_MIN_US?MYY_TICKLESS_MIN_US:cap;
    if(!wait){tickless_restore(h,d);return false;}
    /* Qualify short masked-MIE waits before using longer alarms. */
    if(!d->tick_masked_ok)wait=1000u;
    if(!tickless_program(h,wait,false)){tickless_restore(h,d);return false;}
    atomic_store_explicit(&d->tick_armed,1,memory_order_relaxed);
    idle_line(TIMER_IRQ,1);if(early)idle_line(IPI_IRQ,1);
    atomic_fetch_add_explicit(&d->tick_arms,1,memory_order_relaxed);
    unsigned t=atomic_load_explicit(&d->timer,memory_order_relaxed),i=atomic_load_explicit(&d->ipi,memory_order_relaxed);
    uint32_t a=myy_s31_wall_cycles(),mc=CSR_READ(mcycle);
    if(d->clock.failed){tickless_restore(h,d);return false;}
    /* RISC-V WFI must resume for locally enabled pending IRQ even if MIE=0.
     * Hold MIE=0 through WFI to prevent the doorbell being consumed in the
     * check-to-sleep gap. Enable delivery immediately after returning.
     * Actual CLIC/WFI behavior requires hardware validation. */
    __asm__ volatile("wfi":::"memory");
    uint32_t raw=CSR_READ(mcycle)-mc;
    bool timer_pending=(REG_READ(SYSTIMER_INT_ST_REG)&mask(h))!=0;
    bool ipi_pending=early&&(REG_READ(ipi_reg(h))&1u)!=0;
    IRQ_ON();
    if(timer_pending)(void)idle_wait_count(&d->timer,t,1);
    if(ipi_pending)(void)idle_wait_count(&d->ipi,i,1);
    IRQ_OFF();
    uint32_t dt=myy_s31_wall_cycles()-a;
    bool timer=atomic_load_explicit(&d->timer,memory_order_relaxed)!=t;
    bool ipi=atomic_load_explicit(&d->ipi,memory_order_relaxed)!=i;
    d->wfi_wall+=dt;d->wfi_cpu+=raw;
    atomic_fetch_add_explicit(&d->calls,1,memory_order_relaxed);
    unsigned old=atomic_load_explicit(&d->max_wall,memory_order_relaxed);
    if(dt>old)atomic_store_explicit(&d->max_wall,dt,memory_order_relaxed);
    if(timer)atomic_fetch_add_explicit(&d->tick_timer,1,memory_order_relaxed);
    if(ipi)atomic_fetch_add_explicit(&d->tick_ipi,1,memory_order_relaxed);
    if(!timer&&!ipi)atomic_fetch_add_explicit(&d->tick_other,1,memory_order_relaxed);
    idle_line(TIMER_IRQ,0);idle_line(IPI_IRQ,0);atomic_store_explicit(&d->tick_armed,0,memory_order_relaxed);
    bool stopped=tickless_stop(h);
    if(timer&&dt>=800u*MYY_IDLE_CPU_PER_US&&!d->tick_masked_ok){
        d->tick_masked_ok=true;atomic_store_explicit(&d->tick_masked_published,1,memory_order_relaxed);
    }
    if(timer||ipi)d->tick_empty_streak=0;
    else if(d->tick_empty_streak<8u)d->tick_empty_streak++;
    if(!stopped||d->clock.failed||(timer_pending&&!timer)||(ipi_pending&&!ipi)||d->tick_empty_streak>=8u||myy_idle_fast_failure(&d->fast_streak,dt,timer||ipi)){
        tickless_restore(h,d);return false;
    }
    /* A legitimate other IRQ can end the wait early. Recheck tasks, rather
     * than busy-loop or wait again without a fresh target. */
    return true;
}
#endif
