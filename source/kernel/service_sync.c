#include "service_sync.h"
void ns_lock_init(ns_lock *l){atomic_init(&l->held,0);}
/* One bounded RMW for both ownership transitions. Avoid the separate
 * read-only rejection and plain-store unlock on this recovery candidate.
 * No spinning inside the primitive; callers back off on NS_AGAIN. */
bool ns_lock_try(ns_lock *l){
#ifdef MYY_SERVICE_LEGACY_ATOMICS
    if(atomic_load_explicit(&l->held,memory_order_relaxed))return false;
#endif
    return atomic_exchange_explicit(&l->held,1,memory_order_acq_rel)==0;
}
void ns_lock_release(ns_lock *l){
#ifdef MYY_SERVICE_LEGACY_ATOMICS
    atomic_store_explicit(&l->held,0,memory_order_release);
#else
    (void)atomic_exchange_explicit(&l->held,0,memory_order_release);
#endif
}
bool ns_sem_init(ns_sem *s,uint32_t max,uint32_t initial){if(!s||!max||initial>max)return false;s->max=max;atomic_init(&s->count,initial);ns_lock_init(&s->gate);return true;}
#ifdef MYY_SERVICE_LEGACY_ATOMICS
ns_result ns_sem_take(ns_sem *s){if(!s)return NS_INVALID;uint32_t v=atomic_load_explicit(&s->count,memory_order_relaxed);if(!v)return NS_AGAIN;return atomic_compare_exchange_strong_explicit(&s->count,&v,v-1,memory_order_acquire,memory_order_relaxed)?NS_OK:NS_AGAIN;}
ns_result ns_sem_give(ns_sem *s){if(!s)return NS_INVALID;uint32_t v=atomic_load_explicit(&s->count,memory_order_relaxed);if(v>=s->max)return NS_AGAIN;return atomic_compare_exchange_strong_explicit(&s->count,&v,v+1,memory_order_release,memory_order_relaxed)?NS_OK:NS_AGAIN;}
#else
/* A weak C CAS can still compile to an internal LR/SC retry loop. Use
 * the same bounded AMO gate as the queue instead; count remains atomic for
 * diagnostics. This is not an ISR API. Never wait while holding the gate. */
static ns_result sem_change(ns_sem *s,bool give){
    if(!s)return NS_INVALID;
    if(!ns_lock_try(&s->gate))return NS_AGAIN;
    uint32_t v=atomic_load_explicit(&s->count,memory_order_relaxed);
    bool ok=give?v<s->max:v!=0;
    if(ok)atomic_store_explicit(&s->count,give?v+1:v-1,memory_order_relaxed);
    ns_lock_release(&s->gate);return ok?NS_OK:NS_AGAIN;
}
ns_result ns_sem_take(ns_sem *s){return sem_change(s,false);}
ns_result ns_sem_give(ns_sem *s){return sem_change(s,true);}
#endif
void ns_mutex_init(ns_mutex *m,bool recursive){ns_lock_init(&m->gate);m->owner=0;m->depth=0;m->recursive=recursive;}
ns_result ns_mutex_take(ns_mutex *m,uint32_t token){if(!m||!token)return NS_INVALID;if(!ns_lock_try(&m->gate))return NS_AGAIN;ns_result r=NS_AGAIN;if(!m->owner){m->owner=token;m->depth=1;r=NS_OK;}else if(m->owner==token&&m->recursive&&m->depth!=UINT32_MAX){m->depth++;r=NS_OK;}ns_lock_release(&m->gate);return r;}
ns_result ns_mutex_put(ns_mutex *m,uint32_t token){if(!m||!token)return NS_INVALID;if(!ns_lock_try(&m->gate))return NS_AGAIN;ns_result r=NS_INVALID;if(m->owner==token&&m->depth){if(!--m->depth)m->owner=0;r=NS_OK;}ns_lock_release(&m->gate);return r;}
void ns_event_init(ns_event *e){ns_lock_init(&e->gate);e->bits=0;}
ns_result ns_event_set(ns_event *e,uint32_t mask){if(!e||!mask)return NS_INVALID;if(!ns_lock_try(&e->gate))return NS_AGAIN;e->bits|=mask;ns_lock_release(&e->gate);return NS_OK;}
ns_result ns_event_wait(ns_event *e,uint32_t mask,bool all,bool clear,uint32_t *observed){if(!e||!mask||!observed)return NS_INVALID;*observed=0;if(!ns_lock_try(&e->gate))return NS_AGAIN;uint32_t v=e->bits&mask;bool ok=all?v==mask:v!=0; if(ok){*observed=v;if(clear)e->bits&=~v;}ns_lock_release(&e->gate);return ok?NS_OK:NS_AGAIN;}
static void copy_bytes(unsigned char *d,const unsigned char *s,uint32_t n){for(uint32_t i=0;i<n;i++)d[i]=s[i];}
bool ns_queue_init(ns_queue *q,void *buf,uint32_t bytes,uint32_t cap,uint32_t item){if(!q||!buf||!cap||cap>NS_QUEUE_MAX_CAP||!item||item>NS_QUEUE_MAX_ITEM||bytes<cap*item)return false;ns_lock_init(&q->gate);q->data=buf;q->cap=cap;q->item=item;q->head=q->count=0;return true;}
ns_result ns_queue_send(ns_queue *q,const void *item,bool front){if(!q||!item)return NS_INVALID;if(!ns_lock_try(&q->gate))return NS_AGAIN;if(q->count==q->cap){ns_lock_release(&q->gate);return NS_AGAIN;}uint32_t idx;if(front){q->head=(q->head+q->cap-1)%q->cap;idx=q->head;}else idx=(q->head+q->count)%q->cap;copy_bytes(q->data+idx*q->item,item,q->item);q->count++;ns_lock_release(&q->gate);return NS_OK;}
ns_result ns_queue_recv(ns_queue *q,void *item){if(!q||!item)return NS_INVALID;if(!ns_lock_try(&q->gate))return NS_AGAIN;if(!q->count){ns_lock_release(&q->gate);return NS_AGAIN;}copy_bytes(item,q->data+q->head*q->item,q->item);q->head=(q->head+1)%q->cap;q->count--;ns_lock_release(&q->gate);return NS_OK;}
ns_result ns_arena_take(ns_lock *l,mya_arena *a,mya_owner o,uint32_t n,uint32_t align,mya_handle *h,void **p){if(!h||!p)return NS_INVALID;*h=(mya_handle){UINT32_MAX,0};*p=0;if(!l||!a)return NS_INVALID;if(!ns_lock_try(l))return NS_AGAIN;bool ok=mya_take(a,o,n,align,h,p);ns_lock_release(l);return ok?NS_OK:NS_INVALID;}
ns_result ns_arena_put(ns_lock *l,mya_arena *a,mya_handle h){if(!l||!a)return NS_INVALID;if(!ns_lock_try(l))return NS_AGAIN;bool ok=mya_put(a,h);ns_lock_release(l);return ok?NS_OK:NS_INVALID;}
void ns_tasks_init(ns_tasks *s){for(unsigned i=0;i<NS_TASK_MAX;i++)s->slots[i]=(ns_task){0};s->cursor=0;s->running=false;}
int ns_task_add(ns_tasks *s,ns_fn fn,void *arg,uint64_t due){if(!s||!fn||s->running)return -1;for(unsigned i=0;i<NS_TASK_MAX;i++)if(!s->slots[i].fn){s->slots[i]=(ns_task){fn,arg,due};return (int)i;}return -1;}
bool ns_task_run_one(ns_tasks *s,uint64_t now){if(!s||s->running)return false;for(unsigned i=0;i<NS_TASK_MAX;i++){unsigned j=(s->cursor+i)%NS_TASK_MAX;ns_task *t=&s->slots[j];if(!t->fn||t->due>now)continue;s->cursor=(j+1)%NS_TASK_MAX;s->running=true;uint64_t due=now;ns_step r=t->fn(t->arg,now,&due);s->running=false;if(r==NS_STEP_READY)t->due=now;else if(r==NS_STEP_SLEEP)t->due=due>now?due:now;else *t=(ns_task){0};return true;}return false;}
uint64_t ns_task_next(const ns_tasks *s){uint64_t due=UINT64_MAX;if(s)for(unsigned i=0;i<NS_TASK_MAX;i++)if(s->slots[i].fn&&s->slots[i].due<due)due=s->slots[i].due;return due;}
