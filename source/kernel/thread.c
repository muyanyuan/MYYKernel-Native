#include "thread.h"
#define MARK 0xa5u
static uint64_t add(uint64_t a,uint64_t b){return b>UINT64_MAX-a?UINT64_MAX:a+b;}
uintptr_t nt_guard_enter(nt_sched *s){return s&&s->async?s->async->enter(s->async_arg):0;}
void nt_guard_leave(nt_sched *s,uintptr_t key){if(s&&s->async)s->async->leave(s->async_arg,key);}
static uint64_t now(nt_sched *s){uintptr_t k=nt_guard_enter(s);uint64_t n=s->clock(s->clock_arg);nt_guard_leave(s,k);return n;}
static nt_thread *running(nt_sched *s){return s&&s->current>=0&&s->current<(int)NT_MAX&&s->t[s->current].state==NT_RUNNING?&s->t[s->current]:0;}
#ifdef NT_HOST
static _Thread_local nt_sched *host_current;
static void swap(nt_context *a,nt_context *b){if(swapcontext(a,b)!=0)__builtin_trap();}
#else
static void swap(nt_context *a,nt_context *b){nt_switch(a,b);}
#endif
bool nt_stack_ok(const nt_thread *t){if(!t||!t->stack||t->bytes<NT_MIN_STACK)return false;for(unsigned i=0;i<NT_GUARD;i++)if(t->stack[i]!=MARK)return false;return true;}
size_t nt_stack_peak(const nt_thread *t){if(!t||!t->stack)return 0;size_t i=0;while(i<t->bytes&&t->stack[i]==MARK)i++;return t->bytes-i;}
void nt_init(nt_sched *s,nt_clock clock,void *arg){*s=(nt_sched){.clock=clock,.clock_arg=arg,.current=-1};atomic_init(&s->seq,0);atomic_init(&s->irq_bits,0);}
bool nt_bind_async(nt_sched *s,const nt_async_ops *ops,void *arg){
    if(!s||!ops||!ops->run||!ops->park||!ops->enter||!ops->leave||!ops->reset||!ops->retry_us||s->current!=-1||s->coproc||s->fault)return false;
    for(unsigned i=0;i<NT_MAX;i++)if(s->t[i].state!=NT_FREE)return false;
    s->async=ops;s->async_arg=arg;return true;
}
static bool park(nt_sched *s,nt_state state,uint64_t due,uint64_t retry,uint32_t seen){nt_thread *t=running(s);if(!t)return false;
    if(s->async)return s->async->park(s,state,due,retry,seen,s->async_arg);
    t->due=due;t->retry=retry;t->seen=seen;t->state=state;swap(&t->ctx,&s->root);return running(s)==t;}
void nt_entry(nt_sched *s){nt_thread *t=running(s);if(t){t->fn(s,t->arg);(void)park(s,NT_DONE,0,0,0);}__builtin_trap();}
#ifdef NT_HOST
static void host_entry(void){nt_entry(host_current);}
static __attribute__((noinline)) int host_prepare(nt_thread *t){if(getcontext(&t->ctx)!=0)return -1;t->ctx.uc_stack.ss_sp=t->stack+NT_GUARD;t->ctx.uc_stack.ss_size=t->bytes-NT_GUARD;t->ctx.uc_link=0;makecontext(&t->ctx,host_entry,0);return 0;}
#endif
int nt_create(nt_sched *s,nt_fn fn,void *arg,void *stack,size_t bytes,unsigned priority){
    uintptr_t p=(uintptr_t)stack;
    if(!s||!s->clock||s->current!=-1||s->fault||!fn||!stack||(p&15u)||(bytes&15u)||bytes<NT_MIN_STACK||bytes>UINTPTR_MAX-p)return -1;
    int slot=-1;
    for(unsigned i=0;i<NT_MAX;i++){nt_thread *t=&s->t[i];if(t->state==NT_FREE){if(slot<0)slot=(int)i;continue;}uintptr_t q=(uintptr_t)t->stack;if(p<q+t->bytes&&q<p+bytes)return -1;}
    if(slot<0)return -1;
    nt_thread *t=&s->t[slot];*t=(nt_thread){.fn=fn,.arg=arg,.stack=stack,.bytes=bytes,.priority=priority,.state=NT_READY};
    for(size_t i=0;i<bytes;i++)t->stack[i]=MARK;
#ifdef NT_HOST
    if(host_prepare(t)!=0){*t=(nt_thread){0};return -1;}
#else
    t->ctx.ra=(uint32_t)(uintptr_t)nt_bootstrap;t->ctx.sp=(uint32_t)(p+bytes);t->ctx.s[0]=(uint32_t)(uintptr_t)s;t->ctx.fs_state=0x6000;
#endif
    if(s->async)s->async->reset(s->async_arg,(unsigned)slot);
    return slot;
}
static void ready(nt_sched *s,uint64_t n){uint32_t seq=atomic_load_explicit(&s->seq,memory_order_acquire);for(unsigned i=0;i<NT_MAX;i++){nt_thread *t=&s->t[i];if((t->state==NT_SLEEP&&n>=t->due)||(t->state==NT_BLOCKED&&(n>=t->due||n>=t->retry||seq!=t->seen)))t->state=NT_READY;}}
int nt_run_one(nt_sched *s){if(!s||!s->clock||s->current!=-1||s->fault||(s->async&&s->coproc))return -1;ready(s,now(s));int best=-1;for(unsigned j=0;j<NT_MAX;j++){unsigned i=(s->cursor+j)%NT_MAX;nt_thread *t=&s->t[i];if(t->state==NT_READY&&(best<0||t->priority<s->t[best].priority))best=(int)i;}if(best<0)return 0;nt_thread *t=&s->t[best];if(!nt_stack_ok(t)){t->state=NT_FAULT;s->fault=true;return -1;}s->current=best;s->cursor=((unsigned)best+1)%NT_MAX;t->runs++;t->state=NT_RUNNING;
#ifdef NT_HOST
    host_current=s;
#endif
    int port=0;
    if(s->async)port=s->async->run(s,(unsigned)best,s->async_arg);
    else {if(s->coproc)s->coproc(s->coproc_arg,(unsigned)best,true);
        swap(&s->root,&t->ctx);
        if(s->coproc)s->coproc(s->coproc_arg,(unsigned)best,false);}
    s->current=-1;if(port<0||t->state==NT_RUNNING||!nt_stack_ok(t)){t->state=NT_FAULT;s->fault=true;return -1;}return 1;}
bool nt_reap(nt_sched *s,unsigned id){if(!s||s->current!=-1||id>=NT_MAX||s->t[id].state!=NT_DONE||s->t[id].managed)return false;if(s->async)s->async->reset(s->async_arg,id);s->t[id]=(nt_thread){0};return true;}
bool nt_yield(nt_sched *s){return park(s,NT_READY,0,0,0);}
bool nt_sleep(nt_sched *s,uint64_t us){if(!running(s))return false;return us?park(s,NT_SLEEP,add(now(s),us),0,0):nt_yield(s);}
void nt_notify(nt_sched *s){atomic_fetch_add_explicit(&s->seq,1,memory_order_release);if(s->async&&s->async->notify)s->async->notify(s->async_arg);}
uint64_t nt_next(nt_sched *s){if(!s||!s->clock||s->fault)return UINT64_MAX;uint64_t n=now(s),d=UINT64_MAX;ready(s,n);for(unsigned i=0;i<NT_MAX;i++){nt_thread *t=&s->t[i];if(t->state==NT_READY)return n;if(t->state==NT_SLEEP||t->state==NT_BLOCKED){if(t->due<d)d=t->due;if(t->state==NT_BLOCKED&&t->retry<d)d=t->retry;}}return d;}
/* Sample notification sequence BEFORE resource attempt. A notification in
 * the gap to park is not lost. Periodic retry also covers uninstrumented
 * publishers and transient internal gate contention. No lock held at park. */
#define WAIT_BODY(expr) do{if(!running(s))return NT_INVALID;uint64_t deadline=timeout==NT_FOREVER?NT_FOREVER:add(now(s),timeout);bool first=true;for(;;){uint64_t n=now(s);if(!first&&n>=deadline)return NT_TIMEOUT;first=false;uint32_t seen=atomic_load_explicit(&s->seq,memory_order_acquire);uintptr_t key=nt_guard_enter(s);ns_result r=(expr);nt_guard_leave(s,key);if(r==NS_OK)return NT_OK;if(r==NS_INVALID)return NT_INVALID;n=now(s);if(n>=deadline)return NT_TIMEOUT;if(!park(s,NT_BLOCKED,deadline,add(n,s->async?s->async->retry_us:NT_RETRY_US),seen))return NT_INVALID;}}while(0)
nt_result nt_sem_wait(nt_sched *s,ns_sem *sem,uint64_t timeout){WAIT_BODY(ns_sem_take(sem));}
nt_result nt_queue_recv(nt_sched *s,ns_queue *q,void *p,uint64_t timeout){WAIT_BODY(ns_queue_recv(q,p));}
nt_result nt_queue_send(nt_sched *s,ns_queue *q,const void *p,bool front,uint64_t timeout){WAIT_BODY(ns_queue_send(q,p,front));}
nt_result nt_event_wait(nt_sched *s,ns_event *e,uint32_t mask,bool all,bool clear,uint32_t *out,uint64_t timeout){WAIT_BODY(ns_event_wait(e,mask,all,clear,out));}
nt_result nt_mutex_wait(nt_sched *s,ns_mutex *m,uint32_t token,uint64_t timeout){WAIT_BODY(ns_mutex_take(m,token));}

void nt_irq_post(nt_sched *s,uint32_t bits){if(!s||!bits)return;atomic_fetch_or_explicit(&s->irq_bits,bits,memory_order_release);atomic_fetch_add_explicit(&s->seq,1,memory_order_release);}
static ns_result irq_take(nt_sched *s,uint32_t *bits){if(!bits)return NS_INVALID;*bits=atomic_exchange_explicit(&s->irq_bits,0,memory_order_acq_rel);return *bits?NS_OK:NS_AGAIN;}
nt_result nt_irq_wait(nt_sched *s,uint32_t *bits,uint64_t timeout){WAIT_BODY(irq_take(s,bits));}

/* Root-only managed stack lifecycle. Never release a faulted/active stack. */
bool nt_bind_allocator(nt_sched *s,const nt_stack_allocator *a,void *arg){
    if(!s||!a||!a->take||!a->put||s->current!=-1||s->allocator||s->fault)return false;
    for(unsigned i=0;i<NT_MAX;i++)if(s->t[i].state!=NT_FREE)return false;
    s->allocator=a;s->allocator_arg=arg;return true;
}
ns_result nt_managed_create(nt_sched *s,nt_fn fn,void *arg,mya_owner owner,uint32_t bytes,unsigned prio,int *id){
    if(!id)return NS_INVALID;
    *id=-1;
    if(!s||!s->allocator||!s->clock||s->current!=-1||s->fault||!fn||bytes<NT_MIN_STACK||(bytes&15u)||(unsigned)owner>=MYA_OWNERS)return NS_INVALID;
    unsigned slot=0;while(slot<NT_MAX&&s->t[slot].state!=NT_FREE)slot++;
    if(slot==NT_MAX)return NS_INVALID;
    mya_handle h;void *p=0;ns_result r=s->allocator->take(s->allocator_arg,owner,bytes,64,&h,&p);
    if(r!=NS_OK)return r;
    int n=nt_create(s,fn,arg,p,bytes,prio);
    if(n<0){ /* keep the handle even if rollback contends */
        s->t[slot]=(nt_thread){.state=NT_DONE,.managed=true,.detached=true,.lease=h};*id=(int)slot;
        if(nt_managed_reap(s,slot)==NS_OK)*id=-1;
        return NS_INVALID;
    }
    s->t[n].managed=true;s->t[n].lease=h;*id=n;return NS_OK;
}
ns_result nt_managed_reap(nt_sched *s,unsigned id){
    if(!s||!s->allocator||s->current!=-1||id>=NT_MAX)return NS_INVALID;
    nt_thread *t=&s->t[id];if(t->state!=NT_DONE||!t->managed)return NS_INVALID;
    if(!t->detached){
        if(!nt_stack_ok(t)){t->state=NT_FAULT;s->fault=true;return NS_INVALID;}
        if(s->async)s->async->reset(s->async_arg,id);
        t->detached=true; /* clear architecture references before freeing */
    }
    ns_result r=s->allocator->put(s->allocator_arg,t->lease);
    if(r==NS_OK)*t=(nt_thread){0};
    return r;
}
/* SPSC release/acquire protocol. Producer never modifies rd, consumer never
 * modifies wr. Data publication precedes notification, avoiding a lost wake. */
bool nt_irq_count_init(nt_irq_count *q,uint32_t cap){if(!q||!cap||cap>0x7fffffffu)return false;atomic_init(&q->wr,0);atomic_init(&q->rd,0);q->cap=cap;return true;}
bool nt_irq_queue_init(nt_irq_queue *q,uint32_t cap){return q&&cap<=NT_IRQ_QUEUE_CAP&&cap&&!(cap&(cap-1u))&&nt_irq_count_init(&q->index,cap);}
static ns_result irq_publish(nt_sched *s,nt_irq_count *q,uint32_t *data,uint32_t value){
    if(!s||!q||!q->cap)return NS_INVALID;
    uint32_t w=atomic_load_explicit(&q->wr,memory_order_relaxed),r=atomic_load_explicit(&q->rd,memory_order_acquire);
    if(w-r>=q->cap)return NS_AGAIN;
    if(data)data[w&(q->cap-1u)]=value;
    atomic_store_explicit(&q->wr,w+1u,memory_order_release);
    atomic_fetch_add_explicit(&s->seq,1,memory_order_release);return NS_OK;
}
ns_result nt_irq_count_post(nt_sched *s,nt_irq_count *q){return irq_publish(s,q,0,0);}
ns_result nt_irq_queue_post(nt_sched *s,nt_irq_queue *q,uint32_t v){return q?irq_publish(s,&q->index,q->data,v):NS_INVALID;}
static ns_result irq_consume(nt_irq_count *q,const uint32_t *data,uint32_t *out){
    if(!q||!q->cap||(data&&!out))return NS_INVALID;
    uint32_t r=atomic_load_explicit(&q->rd,memory_order_relaxed),w=atomic_load_explicit(&q->wr,memory_order_acquire);
    if(w==r)return NS_AGAIN;
    if(data)*out=data[r&(q->cap-1u)];
    atomic_store_explicit(&q->rd,r+1u,memory_order_release);return NS_OK;
}
nt_result nt_irq_count_wait(nt_sched *s,nt_irq_count *q,uint64_t timeout){WAIT_BODY(irq_consume(q,0,0));}
nt_result nt_irq_queue_wait(nt_sched *s,nt_irq_queue *q,uint32_t *out,uint64_t timeout){if(!q||!out)return NT_INVALID;WAIT_BODY(irq_consume(&q->index,q->data,out));}
