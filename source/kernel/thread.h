#ifndef MYY_THREAD_H
#define MYY_THREAD_H
#include "service_sync.h"
#include <stddef.h>
/* Pinned stackful threads, one owner hart per scheduler. Root owns lifetime.
 * Cooperative backend requires bounded yields; asynchronous backend has a port
 * timer. No migration/TLS switch or blocking while holding gates or IRQs off.
 * Only explicitly named IRQ APIs are allowed in ISR context. */
#define NT_MAX 4u
#define NT_GUARD 64u
#define NT_MIN_STACK 4096u
#define NT_RETRY_US 1000u
#define NT_FOREVER UINT64_MAX
#ifdef NT_HOST
#include <ucontext.h>
typedef ucontext_t nt_context;
#else
typedef struct {uint32_t ra,sp,s[12],fs[12],fcsr,fs_state;} nt_context;
_Static_assert(sizeof(nt_context)==112,"thread context size");
_Static_assert(offsetof(nt_context,fs)==56,"thread fp offset");
_Static_assert(offsetof(nt_context,fcsr)==104,"thread fcsr offset");
#endif
typedef enum {NT_FREE,NT_READY,NT_RUNNING,NT_SLEEP,NT_BLOCKED,NT_DONE,NT_FAULT} nt_state;
typedef enum {NT_OK,NT_TIMEOUT,NT_INVALID} nt_result;
typedef struct nt_sched nt_sched;
typedef void (*nt_fn)(nt_sched *,void *);
typedef uint64_t (*nt_clock)(void *);
/* Owner-only optional coprocessor hook, invoked at scalar safe points. */
typedef void (*nt_switch_hook)(void *,unsigned,bool);
/* Optional owner-bound architecture backend. Only the backend changes
 * state from an asynchronous trap. A bound scheduler never mixes ABI
 * contexts and full interrupt frames. Hooks are installed before creation. */
typedef struct {
    int (*run)(nt_sched *,unsigned,void *);
    bool (*park)(nt_sched *,nt_state,uint64_t,uint64_t,uint32_t,void *);
    void (*notify)(void *);
    uintptr_t (*enter)(void *);
    void (*leave)(void *,uintptr_t);
    void (*reset)(void *,unsigned); /* invalidate slot-specific port context */
    uint32_t retry_us;
} nt_async_ops;
/* Allocator callbacks run on the owning root only, never on the exiting stack.
 * NS_AGAIN preserves ownership and permits retry. Allocator must provide disjoint
 * aligned memory, and its lifetime must exceed all managed threads. */
typedef struct {
    ns_result (*take)(void *,mya_owner,uint32_t,uint32_t,mya_handle *,void **);
    ns_result (*put)(void *,mya_handle);
} nt_stack_allocator;
typedef struct {nt_context ctx; nt_fn fn; void *arg; unsigned char *stack; size_t bytes; volatile nt_state state; uint64_t due,retry; uint32_t seen,runs; unsigned priority; bool managed,detached; mya_handle lease;} nt_thread;
struct nt_sched {nt_context root; nt_thread t[NT_MAX]; nt_clock clock; void *clock_arg; _Atomic uint32_t seq,irq_bits; int current; unsigned cursor; bool fault; nt_switch_hook coproc; void *coproc_arg; const nt_async_ops *async; void *async_arg; const nt_stack_allocator *allocator; void *allocator_arg;};
void nt_init(nt_sched *,nt_clock,void *);
bool nt_bind_async(nt_sched *,const nt_async_ops *,void *);
/* Protect a SHORT, nonblocking operation from local asynchronous preemption.
 * Never yield/sleep/wait with a guard held. No ISR or cross-core lock API. */
uintptr_t nt_guard_enter(nt_sched *);
void nt_guard_leave(nt_sched *,uintptr_t);
int nt_create(nt_sched *,nt_fn,void *,void *,size_t,unsigned);
int nt_run_one(nt_sched *); /* -1 fault, 0 nothing, 1 slice */
bool nt_reap(nt_sched *,unsigned); /* caller-owned stacks only */
bool nt_bind_allocator(nt_sched *,const nt_stack_allocator *,void *);
/* On NS_INVALID, id can identify a detached lease needing reap (rollback).
 * On NS_AGAIN, retry at a root safe point. Stacks are >= NT_MIN_STACK. */
ns_result nt_managed_create(nt_sched *,nt_fn,void *,mya_owner,uint32_t,unsigned,int *id);
ns_result nt_managed_reap(nt_sched *,unsigned); /* only DONE; faults quarantined */
bool nt_yield(nt_sched *);
bool nt_sleep(nt_sched *,uint64_t us);
uint64_t nt_next(nt_sched *); /* earliest deadline, or now if ready */
/* Bounded latched IRQ events: no locks, no callbacks, no allocation.
 * Post on a live scheduler; remote producer must separately ring its doorbell.
 * Single consumer per scheduler, bits coalesce; not a counting semaphore. */
void nt_irq_post(nt_sched *,uint32_t bits);
/* SPSC: exactly one non-reentrant producer (IRQ), one owner-thread consumer.
 * Internal SRAM objects; init before publishing, no reset while live.
 * Full returns NS_AGAIN, no spin, no silent overwrite. No hardware IPI here.
 * Producer/consumer counters wrap modulo 2^32, capacity < 2^31. */
#define NT_IRQ_QUEUE_CAP 16u
typedef struct { _Atomic uint32_t wr,rd; uint32_t cap; } nt_irq_count;
typedef struct { nt_irq_count index; uint32_t data[NT_IRQ_QUEUE_CAP]; } nt_irq_queue;
bool nt_irq_count_init(nt_irq_count *,uint32_t cap);
bool nt_irq_queue_init(nt_irq_queue *,uint32_t cap);
ns_result nt_irq_count_post(nt_sched *,nt_irq_count *);
ns_result nt_irq_queue_post(nt_sched *,nt_irq_queue *,uint32_t);
nt_result nt_irq_count_wait(nt_sched *,nt_irq_count *,uint64_t timeout);
nt_result nt_irq_queue_wait(nt_sched *,nt_irq_queue *,uint32_t *,uint64_t timeout);
nt_result nt_irq_wait(nt_sched *,uint32_t *bits,uint64_t timeout);
void nt_notify(nt_sched *); /* foreground signal; optional port doorbell */
nt_result nt_sem_wait(nt_sched *,ns_sem *,uint64_t timeout);
nt_result nt_queue_recv(nt_sched *,ns_queue *,void *,uint64_t timeout);
nt_result nt_queue_send(nt_sched *,ns_queue *,const void *,bool,uint64_t timeout);
nt_result nt_event_wait(nt_sched *,ns_event *,uint32_t,bool,bool,uint32_t *,uint64_t timeout);
nt_result nt_mutex_wait(nt_sched *,ns_mutex *,uint32_t,uint64_t timeout);
size_t nt_stack_peak(const nt_thread *);
bool nt_stack_ok(const nt_thread *);
#ifndef NT_HOST
void nt_switch(nt_context *,nt_context *);
void nt_bootstrap(void);
unsigned nt_register_probe(nt_sched *,unsigned);
#endif
#endif
