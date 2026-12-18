#ifndef MYY_NATIVE_H
#define MYY_NATIVE_H
#include <stdint.h>
#include <stddef.h>
#define NK_MAX 8
#define NK_IDLE (-1)
#define NK_STACK 4096u
/* 32 GPR slots (x0 unused), followed by mepc and mstatus, padded to 16 bytes. */
typedef struct { uint32_t x[32], pc, status, pad[2]; } nk_frame;
_Static_assert(sizeof(nk_frame)==144,"trap ABI");
_Static_assert(offsetof(nk_frame,pc)==128 && offsetof(nk_frame,status)==132 && offsetof(nk_frame,pad)==136,"trap CSR offsets");
typedef enum { NK_AUDIO, NK_GRAPHICS, NK_SERVICE } nk_class;
typedef enum { NK_UNUSED, NK_READY, NK_RUNNING, NK_WAIT, NK_DONE } nk_state;
typedef struct {
    nk_state state; nk_class cls;
    uint32_t period, budget, remaining, rel_deadline;
    uint64_t release, deadline, runtime;
    uint32_t misses, throttles, jobs;
    uint8_t reported, unfinished, blocked;
    nk_frame *frame;
} nk_task;
typedef struct { nk_task t[NK_MAX]; int current; unsigned cursor; uint64_t now; uint32_t switches; } nk_sched;
typedef enum { NK_TICK, NK_YIELD, NK_WAIT_PERIOD, NK_EXIT, NK_WAIT_EVENT } nk_event;
void nk_init(nk_sched *s, uint64_t now);
int nk_add(nk_sched *s, nk_class cls, uint32_t period, uint32_t budget, uint32_t deadline, nk_frame *frame);
/* Single owner, interrupts masked; elapsed time is charged to previous running task. */
int nk_dispatch(nk_sched *s, uint64_t now, nk_event event);
/* Owner only. Wake event waiter without granting extra execution budget. */
int nk_wake(nk_sched *s, int id);
#endif
