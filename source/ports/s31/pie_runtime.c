#include "pie_runtime.h"
#include "pie_context.h"
#include "idle_runtime.h"
#include <stdatomic.h>
extern int esp_rom_printf(const char *,...);
/* Separate qualification after both ordinary thread tests finish. No PIE in ISR,
 * root/render callbacks or Core0. Context memory resides in aligned static SRAM. */
#define ROUNDS 32u
static struct {
    myy_pie_image root,ctx[2],expected[2],sample,seed;
    _Alignas(16) uint32_t x[4],y[4],z[4];
    unsigned root_state,error,checks[2],switches,irq_wait,irq_ok,guard,peak[2],distinct;
    unsigned phase,reported,scalar_cycles,pie_cycles;
    uint32_t last; uint64_t elapsed,start;
    _Atomic unsigned done;
} p;
extern unsigned myy_pie_irq_count(void);
#ifdef MYY_PIE_HOST
extern unsigned myy_pie_test_hart(void);
#define HART() myy_pie_test_hart()
static bool sram(const void *a,size_t n){return a&&n&& !((uintptr_t)a&15u);}
#else
#include "soc/soc.h"
static unsigned hart(void){unsigned h;__asm__ volatile("csrr %0,mhartid":"=r"(h));return h;}
#define HART() hart()
static bool sram(const void *a,size_t n){uintptr_t v=(uintptr_t)a;return !(v&15u)&&v>=SOC_DIRAM_DRAM_LOW&&v<SOC_DIRAM_DRAM_HIGH&&n<=SOC_DIRAM_DRAM_HIGH-v;}
#endif
static uint64_t clock_us(void *unused){(void)unused;uint32_t n=myy_s31_wall_cycles();p.elapsed+=(uint32_t)(n-p.last);p.last=n;return p.elapsed/320u;}
static void fail(unsigned e){if(!p.error)p.error=e;}
static bool equal(const myy_pie_image *a,const myy_pie_image *b){for(unsigned i=0;i<215;i++)if(a->bytes[i]!=b->bytes[i])return false;return true;}
static bool different_range(const myy_pie_image *a,const myy_pie_image *b,unsigned first,unsigned end){
    for(unsigned i=first;i<end;i++)if(a->bytes[i]!=b->bytes[i])return true;
    return false;
}
static void make_seed(myy_pie_image *v,unsigned slot){
    for(unsigned i=0;i<224;i++)v->bytes[i]=0;
    for(unsigned i=0;i<208;i++)v->bytes[i]=(uint8_t)(i*13u+slot*71u+11u);
    for(unsigned i=208;i<213;i++)v->bytes[i]=(uint8_t)(i+slot*19u);
    v->bytes[213]=(uint8_t)(slot?0x23:0x12);v->bytes[214]=(uint8_t)(slot?17:5);
}
/* Save current root's state if it was enabled; restore it after each slice. */
static void root_save(void){p.root_state=myy_pie_state();if(p.root_state)myy_pie_save(&p.root);}
static void root_restore(void){if(p.root_state){myy_pie_enable(1);myy_pie_load(&p.root);}myy_pie_enable(p.root_state);}
static void switch_pie(void *unused,unsigned id,bool entering){(void)unused;
    if(id>=2||HART()!=1){fail(1);return;}
    if(entering){root_save();myy_pie_enable(1);myy_pie_load(&p.ctx[id]);}
    else {myy_pie_save(&p.ctx[id]);root_restore();p.switches++;}
}
static void worker(nt_sched *s,void *arg){unsigned id=(unsigned)(uintptr_t)arg;
    for(unsigned j=0;j<ROUNDS;j++){
        myy_pie_save(&p.sample);if(!equal(&p.sample,&p.expected[id])){fail(4);return;}
        p.checks[id]++;
        if(j==1){/* Use already qualified timer/IPI path while registers are live.
                   * Check a real delivered IRQ, not just the WFI return. */
            unsigned n=myy_pie_irq_count();myy_s31_idle_wait_limit(100,true,true,1000);p.irq_wait++;
            if(myy_pie_irq_count()!=n){p.irq_ok++;myy_pie_save(&p.sample);if(!equal(&p.sample,&p.expected[id])){fail(5);return;}}
        }
        if(j+1<ROUNDS&&!nt_yield(s)){fail(6);return;}
    }
}
static void qualify(void){
    root_save();myy_pie_enable(1);
    if(!myy_pie_state()){fail(2);root_restore();return;}
    for(unsigned i=0;i<2;i++){
        make_seed(&p.seed,i);myy_pie_load(&p.seed);myy_pie_save(&p.expected[i]);
        /* Q registers and control bits must match the actual supplied pattern;
         * accumulator/UA/XACC are compared against a canonical readback. */
        for(unsigned j=0;j<128;j++)if(p.expected[i].bytes[j]!=p.seed.bytes[j])fail(3);
        for(unsigned j=213;j<215;j++)if(p.expected[i].bytes[j]!=p.seed.bytes[j])fail(3);
        p.ctx[i]=p.expected[i];
    }
    /* Every tested group must actually differ, so canonical readback cannot
     * turn a stuck register bank into a false preservation PASS. */
    const unsigned cuts[]={0,128,160,192,208,213,215};
    for(unsigned i=0;i<6;i++)if(different_range(&p.expected[0],&p.expected[1],cuts[i],cuts[i+1]))p.distinct|=1u<<i;
    if(p.distinct!=63)fail(3);
    for(unsigned i=0;i<4;i++){p.x[i]=i*113u+7u;p.y[i]=i*31u+9u;}
    uint32_t begin=myy_s31_wall_cycles();for(unsigned i=0;i<256;i++)myy_pie_add4(p.x,p.y,p.z);p.pie_cycles=myy_s31_wall_cycles()-begin;
    for(unsigned i=0;i<4;i++)if(p.z[i]!=p.x[i]+p.y[i])fail(7);
    volatile uint32_t *z=p.z;begin=myy_s31_wall_cycles();for(unsigned j=0;j<256;j++)for(unsigned i=0;i<4;i++)z[i]=p.x[i]+p.y[i];p.scalar_cycles=myy_s31_wall_cycles()-begin;
    root_restore();
}
uint32_t myy_pie_poll(nt_sched *s,void *a,void *b,size_t bytes){
    if(HART()!=1||p.phase==2)return 0;
    if(!p.phase){p.last=myy_s31_wall_cycles();p.start=clock_us(0);
        if(!sram(&p,sizeof p)||!sram(a,bytes)||!sram(b,bytes))fail(1);
        if(!p.error)qualify();
        if(!p.error){nt_init(s,clock_us,0);s->coproc=switch_pie;
            if(nt_create(s,worker,(void *)0,a,bytes,1)!=0||nt_create(s,worker,(void *)1,b,bytes,1)!=1)fail(6);}
        p.phase=1;
    }
    if(!p.error&&nt_run_one(s)<0)fail(6);
    if(clock_us(0)-p.start>2000000u)fail(6);
    bool complete=s->t[0].state==NT_DONE&&s->t[1].state==NT_DONE;
    if(complete||p.error){p.guard=1;for(unsigned i=0;i<2;i++){
        if(!nt_stack_ok(&s->t[i]))p.guard=0;
        p.peak[i]=(unsigned)nt_stack_peak(&s->t[i]);if(complete)(void)nt_reap(s,i);}
        if(!p.error&&(!p.guard||p.checks[0]!=ROUNDS||p.checks[1]!=ROUNDS||p.switches!=2*ROUNDS))fail(8);
        s->coproc=0;p.phase=2;atomic_store_explicit(&p.done,1,memory_order_release);return 0;
    }
    return 500;
}
void myy_pie_report(void){if(HART()!=0||p.reported||!atomic_load_explicit(&p.done,memory_order_acquire))return;p.reported=1;
    esp_rom_printf("MYYK PIE CORE=1 RESULT=%s ERR=%u QREGS=8 FRAME_BYTES=224 CHECK0=%u CHECK1=%u SWITCHES=%u GUARD=%u STACK0=%u STACK1=%u IRQ_WAIT=%u IRQ_OK=%u IRQ_RESULT=%s DISTINCT_MASK=%02x ADD4_PIE_CYCLES=%u ADD4_SCALAR_CYCLES=%u SCOPE=RESIDENT_COOPERATIVE ISR_PIE=OFF PREEMPT=OFF\n",p.error?"FAIL":"PASS",p.error,p.checks[0],p.checks[1],p.switches,p.guard,p.peak[0],p.peak[1],p.irq_wait,p.irq_ok,p.error?"UNQUALIFIED":p.irq_ok==2?"PASS":"UNQUALIFIED",p.distinct,p.pie_cycles,p.scalar_cycles);
}

unsigned myy_pie_result(void){if(!atomic_load_explicit(&p.done,memory_order_acquire))return 0;return !p.error&&p.irq_ok==2?1u:2u;}
