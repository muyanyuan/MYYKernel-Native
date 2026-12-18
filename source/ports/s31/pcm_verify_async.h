#ifndef MYY_PCM_VERIFY_ASYNC_H
#define MYY_PCM_VERIFY_ASYNC_H
#include <stdatomic.h>
#include "pcm_engine.h"
/* Two consumers, serialized through a nonblocking lock. Core0 alone
 * publishes the DMA-released prefix and alone reuses a slot. A result
 * becomes visible only after the whole retired DMA payload was checked.
 * head/tail are modulo 2^32; at most POOL outstanding. */
typedef struct {
    atomic_uint active,lock;
    _Atomic uint32_t head,tail;
    bool ok[MYY_PCM_POOL];
} myy_pcm_verify_queue;
typedef bool (*myy_pcm_verify_fn)(uint32_t block);
enum {MYY_VERIFY_WAIT,MYY_VERIFY_GOOD,MYY_VERIFY_BAD};
static inline bool myy_verify_claim(myy_pcm_verify_queue *q){
    unsigned expected=0;
    return atomic_compare_exchange_strong_explicit(&q->lock,&expected,1u,memory_order_acquire,memory_order_relaxed);
}
static inline void myy_verify_release(myy_pcm_verify_queue *q){atomic_store_explicit(&q->lock,0,memory_order_release);}
static inline bool myy_verify_reset(myy_pcm_verify_queue *q,uint32_t base){
    if(atomic_load_explicit(&q->active,memory_order_acquire)||!myy_verify_claim(q))return false;
    atomic_store_explicit(&q->head,base,memory_order_relaxed);
    atomic_store_explicit(&q->tail,base,memory_order_release);
    myy_verify_release(q);return true;
}
static inline void myy_verify_enable(myy_pcm_verify_queue *q){atomic_store_explicit(&q->active,1,memory_order_release);}
static inline void myy_verify_disable(myy_pcm_verify_queue *q){atomic_store_explicit(&q->active,0,memory_order_release);}
static inline bool myy_verify_pending(const myy_pcm_verify_queue *q){
    return atomic_load_explicit(&q->active,memory_order_acquire)&&
        atomic_load_explicit(&q->head,memory_order_acquire)!=atomic_load_explicit(&q->tail,memory_order_acquire);
}
/* Publish the new prefix; return true only on empty-to-nonempty to ring Core1. */
static inline bool myy_verify_publish(myy_pcm_verify_queue *q,uint32_t done){
    if(!atomic_load_explicit(&q->active,memory_order_acquire))return false;
    uint32_t h=atomic_load_explicit(&q->head,memory_order_relaxed);
    uint32_t t=atomic_load_explicit(&q->tail,memory_order_acquire);
    if(done==h||done-t>MYY_PCM_POOL)return false;
    atomic_store_explicit(&q->head,done,memory_order_release);return h==t||h==atomic_load_explicit(&q->tail,memory_order_acquire);
}
static inline bool myy_verify_step(myy_pcm_verify_queue *q,myy_pcm_verify_fn check){
    if(!myy_verify_claim(q))return false;
    uint32_t t=atomic_load_explicit(&q->tail,memory_order_relaxed);
    uint32_t h=atomic_load_explicit(&q->head,memory_order_acquire);
    bool did=atomic_load_explicit(&q->active,memory_order_acquire)&&h!=t&&h-t<=MYY_PCM_POOL;
    if(did){
        q->ok[MYY_PCM_INDEX(t)]=check(t);
        atomic_store_explicit(&q->tail,t+1u,memory_order_release);
    }
    myy_verify_release(q);return did;
}
/* Core0 queries only its oldest unrecycled block. A published result cannot
 * be overwritten until Core0 recycles that slot and DMA retires it again. */
static inline unsigned myy_verify_result(const myy_pcm_verify_queue *q,uint32_t block){
    uint32_t n=atomic_load_explicit(&q->tail,memory_order_acquire)-block;
    if(!n||n>MYY_PCM_POOL)return MYY_VERIFY_WAIT;
    return q->ok[MYY_PCM_INDEX(block)]?MYY_VERIFY_GOOD:MYY_VERIFY_BAD;
}
#endif
