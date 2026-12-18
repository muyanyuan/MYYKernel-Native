#include "service_probe.h"
void ns_probe_init(ns_probe *p){for(unsigned i=0;i<2;i++){ns_queue_init(&p->q[i].v,p->data[i].v,sizeof(p->data[i].v),8,sizeof(uint32_t));ns_sem_init(&p->sem[i].v,1,0);atomic_init(&p->done[i],0);atomic_init(&p->errors[i],0);p->diag[i]=(ns_probe_diag){0};}ns_mutex_init(&p->mutex,true);ns_event_init(&p->event);p->shared_count=0;}
static ns_step probe_step(void *arg,uint64_t now,uint64_t *next){uint32_t *n=arg;(*n)++;*next=now+10u;return *n==3u?NS_STEP_DONE:NS_STEP_SLEEP;}
static bool probe_tasks(void){ns_tasks t;uint32_t n[2]={0};ns_tasks_init(&t);if(ns_task_add(&t,probe_step,n,0)!=0||ns_task_add(&t,probe_step,n+1,0)!=1)return false;
 for(unsigned i=0;i<3;i++){if(!ns_task_run_one(&t,i*10u)||!ns_task_run_one(&t,i*10u)||ns_task_run_one(&t,i*10u))return false;}
 return n[0]==3&&n[1]==3&&ns_task_next(&t)==UINT64_MAX;}
/* Record the first failing operation; do not silently retry corrupt data. */
#define CHECK_WAIT() do { \
    if(atomic_load_explicit(&p->done[peer],memory_order_acquire)==2){d->cause=NS_PROBE_CAUSE_PEER;goto fail;} \
    if(expired(ctx)){d->cause=NS_PROBE_CAUSE_TIMEOUT;goto fail;} \
}while(0)
#define TRY(op,expr) do { \
    d->step=(op);ns_result rr; \
    while((rr=(expr))==NS_AGAIN){d->retries++;CHECK_WAIT();} \
    if(rr!=NS_OK){d->cause=NS_PROBE_CAUSE_INVALID;goto fail;} \
}while(0)
bool ns_probe_run(ns_probe *p,unsigned h,ns_lock gates[2],mya_arena arenas[2],bool (*expired)(void *),void *ctx){
    if(h>1||!expired)return false;
    unsigned peer=h^1u;uint32_t v,seen;unsigned phase=1;
    ns_probe_diag *d=&p->diag[h];
    if(!probe_tasks()){d->cause=NS_PROBE_CAUSE_MODEL;goto fail;}
    for(unsigned n=0;n<NS_PROBE_OPS;n++){
        d->iteration=n;d->step=NS_PROBE_LOOP;CHECK_WAIT();
        phase=2;v=(h<<31)|n;d->expected=(peer<<31)|n;d->observed=0;
        TRY(NS_PROBE_SEND,ns_queue_send(&p->q[h].v,&v,false));d->tx++;
        TRY(NS_PROBE_RECV,ns_queue_recv(&p->q[peer].v,&v));d->rx++;
        d->step=NS_PROBE_COMPARE;d->observed=v;
        if(v!=d->expected){d->cause=NS_PROBE_CAUSE_DATA;goto fail;}
        phase=3;TRY(NS_PROBE_SEM_GIVE,ns_sem_give(&p->sem[h].v));d->give++;TRY(NS_PROBE_SEM_TAKE,ns_sem_take(&p->sem[peer].v));d->take++;
        phase=4;TRY(NS_PROBE_MUTEX_TAKE,ns_mutex_take(&p->mutex,h+1));TRY(NS_PROBE_MUTEX_RECURSE,ns_mutex_take(&p->mutex,h+1));p->shared_count++;TRY(NS_PROBE_MUTEX_PUT,ns_mutex_put(&p->mutex,h+1));TRY(NS_PROBE_MUTEX_RELEASE,ns_mutex_put(&p->mutex,h+1));
        phase=5;unsigned r=n&1u;mya_handle a;void *ptr;TRY(NS_PROBE_ALLOC,ns_arena_take(&gates[r],&arenas[r],MYA_NETWORK,64,64,&a,&ptr));d->allocs++;
        volatile uint32_t *w=ptr;for(unsigned i=0;i<16;i++)w[i]=(h<<31)|(n<<8)|i;
        bool good=true;for(unsigned i=0;i<16;i++)if(w[i]!=((h<<31)|(n<<8)|i))good=false;
        TRY(NS_PROBE_FREE,ns_arena_put(&gates[r],&arenas[r],a));d->frees++;if(!good){d->step=NS_PROBE_MEMORY_COMPARE;d->cause=NS_PROBE_CAUSE_DATA;goto fail;}
    }
    phase=6;TRY(NS_PROBE_EVENT_SET,ns_event_set(&p->event,1u<<h));TRY(NS_PROBE_EVENT_WAIT,ns_event_wait(&p->event,1u<<peer,false,true,&seen));
    atomic_store_explicit(&p->done[h],1,memory_order_release);return true;
fail:
    atomic_store_explicit(&p->errors[h],phase,memory_order_relaxed);atomic_store_explicit(&p->done[h],2,memory_order_release);return false;
}

/* The old count-only acceptance could miss residual messages/locks. No
 * destructive reset: retain a failing snapshot for diagnosis. */
bool ns_probe_clean(const ns_probe *p,const ns_lock gates[2],const mya_arena arenas[2]){
    if(atomic_load_explicit(&p->done[0],memory_order_acquire)!=1||atomic_load_explicit(&p->done[1],memory_order_acquire)!=1)return false;
    if(p->shared_count!=2u*NS_PROBE_OPS||p->mutex.owner||p->mutex.depth||p->event.bits||atomic_load(&p->mutex.gate.held)||atomic_load(&p->event.gate.held))return false;
    for(unsigned h=0;h<2;h++){
        const ns_probe_diag *d=&p->diag[h];const ns_queue *q=&p->q[h].v;
        if(d->tx!=NS_PROBE_OPS||d->rx!=NS_PROBE_OPS||d->give!=NS_PROBE_OPS||d->take!=NS_PROBE_OPS||d->allocs!=NS_PROBE_OPS||d->frees!=NS_PROBE_OPS)return false;
        if(atomic_load(&p->errors[h])||atomic_load(&q->gate.held)||q->count||atomic_load(&p->sem[h].v.gate.held)||atomic_load(&p->sem[h].v.count)||atomic_load(&gates[h].held))return false;
        mya_stats st=mya_get_stats(&arenas[h]);if(st.used||st.live||st.failures||st.bad_free||st.largest!=st.capacity)return false;
    }return true;
}
