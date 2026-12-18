#ifndef MYY_SERVICE_SYNC_H
#define MYY_SERVICE_SYNC_H
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include "arena.h"
/* Foreground only. All operations bounded/nonblocking; retry at a safe point.
 * Object storage and lifetime owned by caller; init before publication. */
typedef enum { NS_OK, NS_AGAIN, NS_INVALID } ns_result;
typedef struct { _Atomic uint32_t held; } ns_lock;
void ns_lock_init(ns_lock *l);
bool ns_lock_try(ns_lock *l);
void ns_lock_release(ns_lock *l);
/* Foreground-only semaphore, same nonblocking gate as queues. */
typedef struct { _Atomic uint32_t count; uint32_t max; ns_lock gate; } ns_sem;
bool ns_sem_init(ns_sem *s,uint32_t max,uint32_t initial);
ns_result ns_sem_take(ns_sem *s);
ns_result ns_sem_give(ns_sem *s);
typedef struct { ns_lock gate; uint32_t owner,depth; bool recursive; } ns_mutex;
void ns_mutex_init(ns_mutex *m,bool recursive);
ns_result ns_mutex_take(ns_mutex *m,uint32_t token);
ns_result ns_mutex_put(ns_mutex *m,uint32_t token);
typedef struct { ns_lock gate; uint32_t bits; } ns_event;
void ns_event_init(ns_event *e);
ns_result ns_event_set(ns_event *e,uint32_t mask);
ns_result ns_event_wait(ns_event *e,uint32_t mask,bool all,bool clear,uint32_t *observed);
#define NS_QUEUE_MAX_ITEM 256u
#define NS_QUEUE_MAX_CAP 64u
typedef struct { ns_lock gate; unsigned char *data; uint32_t cap,item,head,count; } ns_queue;
bool ns_queue_init(ns_queue *q,void *buf,uint32_t bytes,uint32_t cap,uint32_t item);
ns_result ns_queue_send(ns_queue *q,const void *item,bool front);
ns_result ns_queue_recv(ns_queue *q,void *item);
/* Guard the existing arena rather than allocate a second heap. Every access
 * to the published arena metadata MUST use the same gate. No ISR/DMA use. */
ns_result ns_arena_take(ns_lock *l,mya_arena *a,mya_owner o,uint32_t n,uint32_t align,mya_handle *h,void **p);
ns_result ns_arena_put(ns_lock *l,mya_arena *a,mya_handle h);
/* Cooperative service tasks, one owner hart per table. Callback must return;
 * no blocking call stack, preemption, priority inheritance or FreeRTOS ABI. */
#define NS_TASK_MAX 8u
typedef enum {NS_STEP_READY, NS_STEP_SLEEP, NS_STEP_DONE} ns_step;
typedef ns_step (*ns_fn)(void *arg,uint64_t now_us,uint64_t *next_us);
typedef struct {ns_fn fn; void *arg; uint64_t due;} ns_task;
typedef struct {ns_task slots[NS_TASK_MAX]; unsigned cursor; bool running;} ns_tasks;
void ns_tasks_init(ns_tasks *s);
int ns_task_add(ns_tasks *s,ns_fn fn,void *arg,uint64_t due);
bool ns_task_run_one(ns_tasks *s,uint64_t now);
uint64_t ns_task_next(const ns_tasks *s);
#endif
