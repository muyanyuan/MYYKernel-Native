#include "wireless_abi.h"
#define GEN_MAX 0xffffffu
static bool root(wa_ctx *c){return c&&c->sched&&c->sched->current==-1&&!c->sched->fault;}
static bool quiet(wa_ctx *c){if(!root(c))return false;for(unsigned i=0;i<NT_MAX;i++)if(c->sched->t[i].state!=NT_FREE)return false;return true;}
void wa_init(wa_ctx *c,nt_sched *s,const nt_stack_allocator *a,void *arg){*c=(wa_ctx){.sched=s,.alloc=a,.arg=arg};}
uint64_t wa_ticks_us(uint32_t t){return t==WA_FOREVER?NT_FOREVER:(uint64_t)t*WA_TICK_US;}
uint32_t wa_ms_ticks(uint32_t ms){return ms==UINT32_MAX?UINT32_MAX-1u:ms;}
static wa_object *lookup(wa_ctx *c,wa_handle h,wa_kind k){unsigned i=h&255u;if(!c||!i||i>WA_SLOTS)return 0;wa_object *o=&c->obj[i-1];return o->kind!=WA_NONE&&o->gen==(h>>8)&&(k==WA_NONE||k==o->kind)?o:0;}
static wa_object *reserve(wa_ctx *c,wa_handle *h){if(!root(c))return 0;for(unsigned i=0;i<WA_SLOTS;i++){wa_object *o=&c->obj[i];if(o->kind==WA_NONE&&o->gen<GEN_MAX){o->gen++;*h=(o->gen<<8)|(i+1);return o;}}return 0;}
wa_handle wa_sem_create(wa_ctx *c,uint32_t max,uint32_t initial){wa_handle h=0;wa_object *o=reserve(c,&h);if(!o||!ns_sem_init(&o->u.sem,max,initial))return 0;o->kind=WA_SEM;return h;}
wa_handle wa_mutex_create(wa_ctx *c,bool recursive){wa_handle h=0;wa_object *o=reserve(c,&h);if(!o)return 0;ns_mutex_init(&o->u.mutex,recursive);o->kind=WA_MUTEX;return h;}
wa_handle wa_queue_create(wa_ctx *c,uint32_t cap,uint32_t item){
    if(!c||!c->alloc||!cap||cap>NS_QUEUE_MAX_CAP||!item||item>NS_QUEUE_MAX_ITEM||cap*item>WA_QUEUE_BYTES)return 0;
    wa_handle h=0;wa_object *o=reserve(c,&h);if(!o)return 0;void *p=0;
    if(c->alloc->take(c->arg,MYA_NETWORK,cap*item,64,&o->lease,&p)!=NS_OK)return 0;
    /* Inputs validated above; allocator guarantees valid buffer. */
    if(!ns_queue_init(&o->u.queue,p,cap*item,cap,item)){o->kind=WA_QUEUE;(void)wa_delete(c,h);return 0;}
    o->kind=WA_QUEUE;return h;
}
ns_result wa_delete(wa_ctx *c,wa_handle h){if(!quiet(c)||c->timer_polling)return NS_INVALID;wa_object *o=lookup(c,h,WA_NONE);if(!o)return NS_INVALID;if(o->kind==WA_MUTEX&&o->u.mutex.depth)return NS_AGAIN;if(o->kind==WA_QUEUE){ns_result r=c->alloc->put(c->arg,o->lease);if(r!=NS_OK)return r;}o->kind=WA_NONE;return NS_OK;}
static nt_result status(ns_result r){return r==NS_OK?NT_OK:r==NS_AGAIN?NT_TIMEOUT:NT_INVALID;}
static bool task(wa_ctx *c){return c&&c->sched&&c->sched->current>=0&&c->sched->current<(int)NT_MAX&&c->sched->t[c->sched->current].state==NT_RUNNING;}
static uint32_t token(wa_ctx *c){return task(c)?(uint32_t)c->sched->current+2u:root(c)?1u:0u;}
/* A blocked operation retains its object reference. Deletion requires all tasks
 * reaped, so no handle can be invalidated while a waiter is suspended. */
nt_result wa_sem_take(wa_ctx *c,wa_handle h,uint32_t t){wa_object *o=lookup(c,h,WA_SEM);if(!o)return NT_INVALID;if(task(c))return nt_sem_wait(c->sched,&o->u.sem,wa_ticks_us(t));return root(c)&&!t?status(ns_sem_take(&o->u.sem)):NT_INVALID;}
ns_result wa_sem_give(wa_ctx *c,wa_handle h){wa_object *o=lookup(c,h,WA_SEM);if(!o||!token(c))return NS_INVALID;uintptr_t k=nt_guard_enter(c->sched);ns_result r=ns_sem_give(&o->u.sem);nt_guard_leave(c->sched,k);if(r==NS_OK)nt_notify(c->sched);return r;}
nt_result wa_mutex_lock(wa_ctx *c,wa_handle h,uint32_t t){wa_object *o=lookup(c,h,WA_MUTEX);uint32_t own=token(c);if(!o||!own)return NT_INVALID;if(task(c))return nt_mutex_wait(c->sched,&o->u.mutex,own,wa_ticks_us(t));return !t?status(ns_mutex_take(&o->u.mutex,own)):NT_INVALID;}
ns_result wa_mutex_unlock(wa_ctx *c,wa_handle h){wa_object *o=lookup(c,h,WA_MUTEX);uint32_t own=token(c);if(!o||!own)return NS_INVALID;uintptr_t k=nt_guard_enter(c->sched);ns_result r=ns_mutex_put(&o->u.mutex,own);nt_guard_leave(c->sched,k);if(r==NS_OK)nt_notify(c->sched);return r;}
nt_result wa_queue_send(wa_ctx *c,wa_handle h,const void *v,bool front,uint32_t t){wa_object *o=lookup(c,h,WA_QUEUE);if(!o||!v)return NT_INVALID;nt_result r=task(c)?nt_queue_send(c->sched,&o->u.queue,v,front,wa_ticks_us(t)):root(c)&&!t?status(ns_queue_send(&o->u.queue,v,front)):NT_INVALID;if(r==NT_OK)nt_notify(c->sched);return r;}
nt_result wa_queue_recv(wa_ctx *c,wa_handle h,void *v,uint32_t t){wa_object *o=lookup(c,h,WA_QUEUE);if(!o||!v)return NT_INVALID;nt_result r=task(c)?nt_queue_recv(c->sched,&o->u.queue,v,wa_ticks_us(t)):root(c)&&!t?status(ns_queue_recv(&o->u.queue,v)):NT_INVALID;if(r==NT_OK)nt_notify(c->sched);return r;}
ns_result wa_queue_count(wa_ctx *c,wa_handle h,uint32_t *n){wa_object *o=lookup(c,h,WA_QUEUE);if(!o||!n||!token(c))return NS_INVALID;uintptr_t k=nt_guard_enter(c->sched);ns_result r=NS_AGAIN;if(ns_lock_try(&o->u.queue.gate)){*n=o->u.queue.count;ns_lock_release(&o->u.queue.gate);r=NS_OK;}nt_guard_leave(c->sched,k);return r;}
void *wa_alloc(wa_ctx *c,uint32_t bytes,bool zero){if(!root(c)||!c->alloc||!bytes)return 0;for(unsigned i=0;i<WA_HEAP_SLOTS;i++){wa_heap *h=&c->heap[i];if(h->ptr)continue;void *p=0;if(c->alloc->take(c->arg,MYA_NETWORK,bytes,64,&h->lease,&p)!=NS_OK)return 0;h->ptr=p;h->bytes=bytes;h->retired=false;if(zero)for(uint32_t j=0;j<bytes;j++)((unsigned char*)p)[j]=0;return p;}return 0;}
ns_result wa_free(wa_ctx *c,void *p){if(!quiet(c))return NS_INVALID;if(!p)return NS_OK;for(unsigned i=0;i<WA_HEAP_SLOTS;i++){wa_heap *h=&c->heap[i];if(h->ptr==p&&!h->retired){ns_result r=c->alloc->put(c->arg,h->lease);if(r==NS_OK)*h=(wa_heap){0};return r;}}return NS_INVALID;}
ns_result wa_task_create(wa_ctx *c,nt_fn fn,void *arg,uint32_t bytes,unsigned prio,int *id){if(!root(c)||prio>15)return NS_INVALID;return nt_managed_create(c->sched,fn,arg,MYA_NETWORK,bytes,15u-prio,id);}
ns_result wa_task_reap(wa_ctx *c,unsigned id){if(!root(c)||id>=NT_MAX)return NS_INVALID;/* Never recycle an owner token while its mutex is held. */for(unsigned i=0;i<WA_SLOTS;i++)if(c->obj[i].kind==WA_MUTEX&&c->obj[i].u.mutex.owner==id+2u)return NS_INVALID;return nt_managed_reap(c->sched,id);}
unsigned wa_selftest(wa_ctx *c){
    if(!quiet(c)||wa_ticks_us(WA_FOREVER)!=NT_FOREVER||wa_ticks_us(12)!=12000)return 1;
    wa_handle s=wa_sem_create(c,2,1),m=wa_mutex_create(c,true),q=wa_queue_create(c,2,4);unsigned e=0;uint32_t a=17,b=42,v=0,n=0;
    if(!s||!m||!q)e=2;
    else if(wa_sem_take(c,s,0)!=NT_OK||wa_sem_take(c,s,0)!=NT_TIMEOUT||wa_sem_give(c,s)!=NS_OK)e=3;
    else if(wa_mutex_lock(c,m,0)!=NT_OK||wa_mutex_lock(c,m,0)!=NT_OK||wa_mutex_unlock(c,m)!=NS_OK||wa_mutex_unlock(c,m)!=NS_OK)e=4;
    else if(wa_queue_send(c,q,&a,false,0)!=NT_OK||wa_queue_send(c,q,&b,true,0)!=NT_OK||wa_queue_send(c,q,&a,false,0)!=NT_TIMEOUT||wa_queue_count(c,q,&n)!=NS_OK||n!=2||wa_queue_recv(c,q,&v,0)!=NT_OK||v!=b||wa_queue_recv(c,q,&v,0)!=NT_OK||v!=a)e=5;
    void *p=wa_alloc(c,128,true);if(!p){if(!e)e=6;}else{for(unsigned i=0;i<128;i++)if(((unsigned char*)p)[i]&&!e)e=6;if(wa_free(c,p)!=NS_OK&&!e)e=7;}
    if(q&&wa_delete(c,q)!=NS_OK&&!e)e=7;
    if(m&&wa_delete(c,m)!=NS_OK&&!e)e=7;
    if(s&&wa_delete(c,s)!=NS_OK&&!e)e=7;
    if(!e&&wa_sem_take(c,s,0)!=NT_INVALID)e=8;
    return e;
}

/* Owner-hart foreground only. The local guard covers the complete broadcast,
 * not a wait. Latch one snapshot per waiter before clearing the union. */
static bool event_match(uint32_t bits,uint32_t mask,bool all){return all?(bits&mask)==mask:(bits&mask)!=0;}
wa_handle wa_event_create(wa_ctx *c){wa_handle h=0;wa_object *o=reserve(c,&h);if(!o)return 0;o->u.event=(wa_event){0};for(unsigned i=0;i<NT_MAX;i++)ns_sem_init(&o->u.event.wait[i].wake,1,0);o->kind=WA_EVENT;return h;}
ns_result wa_event_set(wa_ctx *c,wa_handle h,uint32_t bits,uint32_t *after){
    wa_object *o=lookup(c,h,WA_EVENT);if(!o||!token(c)||!after||(bits&~WA_EVENT_BITS))return NS_INVALID;
    uintptr_t k=nt_guard_enter(c->sched);wa_event *e=&o->u.event;uint32_t snapshot=e->bits|bits,clear=0;ns_result r=NS_OK;
    for(unsigned i=0;i<NT_MAX;i++){wa_waiter *w=&e->wait[i];if(w->active&&!w->delivered&&event_match(snapshot,w->mask,w->all)){
        if(ns_sem_give(&w->wake)!=NS_OK){r=NS_INVALID;continue;}
        w->value=snapshot;w->delivered=true;if(w->clear)clear|=w->mask;
    }}
    e->bits=snapshot&~clear;*after=e->bits;nt_guard_leave(c->sched,k);nt_notify(c->sched);return r;
}
ns_result wa_event_clear(wa_ctx *c,wa_handle h,uint32_t bits,uint32_t *before){wa_object *o=lookup(c,h,WA_EVENT);if(!o||!token(c)||!before||(bits&~WA_EVENT_BITS))return NS_INVALID;uintptr_t k=nt_guard_enter(c->sched);*before=o->u.event.bits;o->u.event.bits&=~bits;nt_guard_leave(c->sched,k);return NS_OK;}
nt_result wa_event_wait(wa_ctx *c,wa_handle h,uint32_t mask,bool all,bool clear,uint32_t ticks,uint32_t *snapshot){
    wa_object *o=lookup(c,h,WA_EVENT);if(!o||!token(c)||!snapshot||!mask||(mask&~WA_EVENT_BITS)||(!task(c)&&ticks))return NT_INVALID;
    wa_event *e=&o->u.event;uintptr_t k=nt_guard_enter(c->sched);*snapshot=e->bits;
    if(event_match(e->bits,mask,all)){if(clear)e->bits&=~mask;nt_guard_leave(c->sched,k);return NT_OK;}
    if(!ticks){nt_guard_leave(c->sched,k);return NT_TIMEOUT;}
    wa_waiter *w=&e->wait[c->sched->current];if(w->active){nt_guard_leave(c->sched,k);return NT_INVALID;}
    ns_sem_init(&w->wake,1,0);w->mask=mask;w->all=all;w->clear=clear;w->active=true;w->delivered=false;
    nt_guard_leave(c->sched,k);nt_result r=nt_sem_wait(c->sched,&w->wake,wa_ticks_us(ticks));
    k=nt_guard_enter(c->sched);
    if(w->delivered){*snapshot=w->value;r=NT_OK;}
    else{*snapshot=e->bits;if(r==NT_TIMEOUT&&event_match(e->bits,mask,all)){if(clear)e->bits&=~mask;r=NT_OK;}}
    w->active=false;w->delivered=false;nt_guard_leave(c->sched,k);return r;
}
/* Fixed-slot software timers. Time is monotonic microseconds; missed periodic
 * deadlines coalesce (no unbounded catch-up). Callbacks run on root, not ISR. */
wa_handle wa_timer_create(wa_ctx *c,wa_timer_fn fn,void *arg){if(!fn)return 0;wa_handle h=0;wa_object *o=reserve(c,&h);if(!o)return 0;o->u.timer=(wa_timer){.fn=fn,.arg=arg};o->kind=WA_TIMER;return h;}
ns_result wa_timer_arm(wa_ctx *c,wa_handle h,uint64_t us,bool repeat){wa_object *o=lookup(c,h,WA_TIMER);if(!o||!root(c)||!c->sched->clock||!us)return NS_INVALID;uint64_t n=c->sched->clock(c->sched->clock_arg);if(us>=UINT64_MAX-n)return NS_INVALID;o->u.timer.due=n+us;o->u.timer.period=repeat?us:0;o->u.timer.armed=true;return NS_OK;}
ns_result wa_timer_disarm(wa_ctx *c,wa_handle h){wa_object *o=lookup(c,h,WA_TIMER);if(!o||!root(c))return NS_INVALID;o->u.timer.armed=false;return NS_OK;}
uint64_t wa_timer_next(wa_ctx *c){uint64_t next=UINT64_MAX;if(!root(c))return next;for(unsigned i=0;i<WA_SLOTS;i++){wa_object *o=&c->obj[i];if(o->kind==WA_TIMER&&o->u.timer.armed&&o->u.timer.due<next)next=o->u.timer.due;}return next;}
int wa_timer_poll(wa_ctx *c){if(!root(c)||!c->sched->clock||c->timer_polling)return -1;uint64_t n=c->sched->clock(c->sched->clock_arg),due=wa_timer_next(c);if(due==UINT64_MAX||due>n)return 0;for(unsigned i=0;i<WA_SLOTS;i++){wa_object *o=&c->obj[i];wa_timer *t=&o->u.timer;if(o->kind!=WA_TIMER||!t->armed||t->due!=due)continue;
    if(t->period&&t->period<UINT64_MAX-n)t->due=n+t->period;else t->armed=false;
    c->timer_polling=true;t->fn(t->arg);c->timer_polling=false;return 1;}return -1;}
/* No vendor heap contract yet: root only, bounded slots, no DMA qualification.
 * On failed old-lease release, original allocation stays valid; a contended
 * rollback is tracked as retired, never handed out, collect retries it. */
void *wa_calloc(wa_ctx *c,size_t n,size_t bytes){if(!n||!bytes||n>UINT32_MAX/bytes)return 0;return wa_alloc(c,(uint32_t)(n*bytes),true);}
ns_result wa_heap_collect(wa_ctx *c){if(!quiet(c)||!c->alloc)return NS_INVALID;ns_result result=NS_OK;for(unsigned i=0;i<WA_HEAP_SLOTS;i++){wa_heap *h=&c->heap[i];if(!h->ptr||!h->retired)continue;ns_result r=c->alloc->put(c->arg,h->lease);if(r==NS_OK)*h=(wa_heap){0};else if(r==NS_INVALID||result==NS_OK)result=r;}return result;}
void *wa_realloc(wa_ctx *c,void *p,size_t n){if(!quiet(c)||!n||n>UINT32_MAX)return 0;if(!p)return wa_alloc(c,(uint32_t)n,false);wa_heap *old=0;for(unsigned i=0;i<WA_HEAP_SLOTS;i++)if(c->heap[i].ptr==p&&!c->heap[i].retired){old=&c->heap[i];break;}if(!old)return 0;if(n==old->bytes)return p;
    void *q=wa_alloc(c,(uint32_t)n,false);if(!q)return 0;uint32_t count=n<old->bytes?(uint32_t)n:old->bytes;for(uint32_t i=0;i<count;i++)((unsigned char*)q)[i]=((unsigned char*)p)[i];
    if(wa_free(c,p)==NS_OK)return q;
    if(wa_free(c,q)!=NS_OK)for(unsigned i=0;i<WA_HEAP_SLOTS;i++)if(c->heap[i].ptr==q)c->heap[i].retired=true;
    return 0;
}
static void smoke_timer(void *p){(*(unsigned*)p)++;}
unsigned wa_extended_selftest(wa_ctx *c,uint64_t *test_clock){
    if(!quiet(c)||!test_clock||!c->sched->clock||c->sched->clock_arg!=test_clock||*test_clock>UINT64_MAX-1000)return 1;
    unsigned fired=0;wa_handle e=wa_event_create(c),t=wa_timer_create(c,smoke_timer,&fired);uint32_t v=0;unsigned err=0;
    if(!e||!t)err=2;
    else if(wa_event_set(c,e,5,&v)!=NS_OK||v!=5||wa_event_wait(c,e,3,true,false,0,&v)!=NT_TIMEOUT||v!=5||wa_event_wait(c,e,1,false,true,0,&v)!=NT_OK||v!=5||wa_event_clear(c,e,4,&v)!=NS_OK||v!=4)err=3;
    if(t){uint64_t start=*test_clock;if(wa_timer_arm(c,t,100,true)!=NS_OK||wa_timer_next(c)!=start+100||wa_timer_poll(c)!=0){if(!err)err=4;}
        *test_clock=start+100;if(wa_timer_poll(c)!=1||fired!=1||wa_timer_next(c)!=start+200){if(!err)err=4;}
        *test_clock=start+450;if(wa_timer_poll(c)!=1||fired!=2||wa_timer_poll(c)!=0||wa_timer_next(c)!=start+550){if(!err)err=4;}
        if(wa_timer_disarm(c,t)!=NS_OK||wa_timer_next(c)!=UINT64_MAX||wa_delete(c,t)!=NS_OK){if(!err)err=4;}}
    if(e&&wa_delete(c,e)!=NS_OK&&!err)err=5;
    unsigned char *p=wa_calloc(c,8,8);if(!p){if(!err)err=6;}else{for(unsigned i=0;i<64;i++){if(p[i]&&!err)err=6;p[i]=(unsigned char)i;}unsigned char *q=wa_realloc(c,p,128);if(!q){if(!err)err=7;(void)wa_free(c,p);}else{for(unsigned i=0;i<64;i++)if(q[i]!=i&&!err)err=7;if(wa_free(c,q)!=NS_OK&&!err)err=8;}}
    if(wa_heap_collect(c)!=NS_OK&&!err)err=8;
    return err;
}
