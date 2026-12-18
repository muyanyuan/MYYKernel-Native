#ifndef MYY_WIRELESS_ABI_H
#define MYY_WIRELESS_ABI_H
#include "thread.h"
/* RF-OFF native resource bridge, NOT a vendor OSI table. One owner hart;
 * root creates/deletes objects/tasks; foreground calls only. No remote/ISR use.
 * Object handles are generation-tagged, never dereferenced as pointers. */
#define WA_SLOTS 8u
#define WA_HEAP_SLOTS 8u
#define WA_QUEUE_BYTES 4096u
#define WA_TICK_US 1000u
#define WA_FOREVER UINT32_MAX
typedef uint32_t wa_handle;
typedef enum {WA_NONE,WA_SEM,WA_MUTEX,WA_QUEUE,WA_EVENT,WA_TIMER} wa_kind;
/* Event group: 24 user bits, broadcast snapshot before clear; one wait per
 * local thread. Timers are root-polled, callbacks must return, no ISR use. */
#define WA_EVENT_BITS 0xffffffu
typedef struct { ns_sem wake; uint32_t mask,value; bool active,delivered,all,clear; } wa_waiter;
typedef struct { uint32_t bits; wa_waiter wait[NT_MAX]; } wa_event;
typedef void (*wa_timer_fn)(void *);
typedef struct { wa_timer_fn fn; void *arg; uint64_t due,period; bool armed; } wa_timer;
typedef struct {wa_kind kind; uint32_t gen; union {ns_sem sem;ns_mutex mutex;ns_queue queue;wa_event event;wa_timer timer;} u; mya_handle lease;} wa_object;
typedef struct {void *ptr; mya_handle lease; uint32_t bytes;bool retired;} wa_heap;
typedef struct {nt_sched *sched; const nt_stack_allocator *alloc; void *arg; wa_object obj[WA_SLOTS]; wa_heap heap[WA_HEAP_SLOTS];bool timer_polling;} wa_ctx;
void wa_init(wa_ctx *,nt_sched *,const nt_stack_allocator *,void *);
uint64_t wa_ticks_us(uint32_t ticks);
uint32_t wa_ms_ticks(uint32_t ms);
wa_handle wa_sem_create(wa_ctx *,uint32_t max,uint32_t initial);
wa_handle wa_mutex_create(wa_ctx *,bool recursive);
wa_handle wa_queue_create(wa_ctx *,uint32_t cap,uint32_t item);
ns_result wa_delete(wa_ctx *,wa_handle); /* root, no live tasks */
nt_result wa_sem_take(wa_ctx *,wa_handle,uint32_t ticks);
ns_result wa_sem_give(wa_ctx *,wa_handle);
nt_result wa_mutex_lock(wa_ctx *,wa_handle,uint32_t ticks);
ns_result wa_mutex_unlock(wa_ctx *,wa_handle);
nt_result wa_queue_send(wa_ctx *,wa_handle,const void *,bool front,uint32_t ticks);
nt_result wa_queue_recv(wa_ctx *,wa_handle,void *,uint32_t ticks);
ns_result wa_queue_count(wa_ctx *,wa_handle,uint32_t *);
wa_handle wa_event_create(wa_ctx *);
ns_result wa_event_set(wa_ctx *,wa_handle,uint32_t bits,uint32_t *after);
ns_result wa_event_clear(wa_ctx *,wa_handle,uint32_t bits,uint32_t *before);
nt_result wa_event_wait(wa_ctx *,wa_handle,uint32_t mask,bool all,bool clear,uint32_t ticks,uint32_t *snapshot);
wa_handle wa_timer_create(wa_ctx *,wa_timer_fn,void *);
ns_result wa_timer_arm(wa_ctx *,wa_handle,uint64_t us,bool repeat);
ns_result wa_timer_disarm(wa_ctx *,wa_handle);
uint64_t wa_timer_next(wa_ctx *);
int wa_timer_poll(wa_ctx *); /* root, <=1 callback, -1 invalid/reentrant */
void *wa_calloc(wa_ctx *,size_t,size_t);
void *wa_realloc(wa_ctx *,void *,size_t); /* quiet root only; zero rejected, use wa_free */
ns_result wa_heap_collect(wa_ctx *); /* retry retired leases at quiet root */
void *wa_alloc(wa_ctx *,uint32_t bytes,bool zero);
ns_result wa_free(wa_ctx *,void *);
/* Root-only task creation; vendor priority increases with urgency, native decreases. */
ns_result wa_task_create(wa_ctx *,nt_fn,void *,uint32_t bytes,unsigned prio,int *id);
ns_result wa_task_reap(wa_ctx *,unsigned id);
unsigned wa_extended_selftest(wa_ctx *,uint64_t *test_clock);
unsigned wa_selftest(wa_ctx *); /* root smoke, returns failure step or 0 */
#endif
