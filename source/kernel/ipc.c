#include "ipc.h"
void nk_mail_init(nk_mailbox*q){atomic_init(&q->head,0);atomic_init(&q->tail,0);}
int nk_mail_push(nk_mailbox*q,nk_msg m){
    uint32_t h=atomic_load_explicit(&q->head,memory_order_relaxed);
    uint32_t t=atomic_load_explicit(&q->tail,memory_order_acquire);
    if(h-t>=NK_IPC_CAP)return 0;
    q->slots[h%NK_IPC_CAP]=m;
    atomic_store_explicit(&q->head,h+1,memory_order_release);return 1;
}
int nk_mail_pop(nk_mailbox*q,nk_msg*m){
    uint32_t t=atomic_load_explicit(&q->tail,memory_order_relaxed);
    uint32_t h=atomic_load_explicit(&q->head,memory_order_acquire);
    if(t==h)return 0;
    *m=q->slots[t%NK_IPC_CAP];
    atomic_store_explicit(&q->tail,t+1,memory_order_release);return 1;
}
int nk_mail_pending(nk_mailbox*q){return atomic_load_explicit(&q->head,memory_order_acquire)!=atomic_load_explicit(&q->tail,memory_order_relaxed);}
