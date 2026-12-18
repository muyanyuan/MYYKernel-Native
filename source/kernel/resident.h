#ifndef MYY_RESIDENT_H
#define MYY_RESIDENT_H
#include <stdbool.h>
#include <stdint.h>
/* Core-local, run-to-completion service dispatcher. Only the owner hart
 * calls these APIs. IRQs never enter the dispatcher. Cross-hart requests
 * continue to use acquire/release mailboxes. No arbitrary preemption. */
#define NR_MAX 8u
#define NR_IDLE NR_MAX
typedef bool (*nr_step)(void *);
typedef uint32_t (*nr_clock)(void);
typedef struct {
    nr_step step; void *arg; unsigned priority;
    bool pending, enabled, started;
    uint32_t posted_at, last_start, runs, merges, failures;
    uint32_t max_wait, max_gap, max_wall;
    uint64_t wall_cycles, own_wall_cycles;
    uint32_t child_wall;
} nr_task;
typedef struct {
    nr_task task[NR_MAX]; nr_clock clock;
    unsigned count, active, cursor;
    uint32_t dispatches, checkpoints;
    uint64_t root_wall_cycles; /* no double count of nested safe points */
} nr_sched;
static inline void nr_init(nr_sched *s,nr_clock clock){
    *s=(nr_sched){.clock=clock,.active=NR_IDLE};
}
static inline int nr_add(nr_sched *s,unsigned priority,nr_step step,void *arg){
    if(!s->clock||!step||s->count>=NR_MAX||s->active!=NR_IDLE)return -1;
    unsigned i=s->count++;s->task[i]=(nr_task){.step=step,.arg=arg,.priority=priority,.enabled=true};return (int)i;
}
static inline bool nr_post(nr_sched *s,unsigned i){
    if(i>=s->count||!s->task[i].enabled)return false;
    nr_task *t=&s->task[i];
    if(t->pending)t->merges++;
    else {t->pending=true;t->posted_at=s->clock();}
    return true;
}
/* Higher priority = lower number. Nested calls at explicit safe points may
 * service only strictly higher priority work, never re-enter a running job.
 * Durations are wall cycles (include IRQs and nested service). Unsigned
 * differences tolerate one mcycle wrap; no individual job may span 2^32 cycles. */
static inline int nr_run(nr_sched *s){
    unsigned best=NR_IDLE,previous=s->active;
    for(unsigned j=0;j<s->count;j++){
        unsigned i=(s->cursor+j)%s->count;nr_task *t=&s->task[i];
        if(!t->enabled||!t->pending)continue;
        if(previous!=NR_IDLE&&t->priority>=s->task[previous].priority)continue;
        if(best==NR_IDLE||t->priority<s->task[best].priority)best=i;
    }
    if(best==NR_IDLE)return 0;
    nr_task *t=&s->task[best];uint32_t start=s->clock(),wait=start-t->posted_at;
    if(wait>t->max_wait)t->max_wait=wait;
    if(t->started){uint32_t gap=start-t->last_start;if(gap>t->max_gap)t->max_gap=gap;}
    t->started=true;t->last_start=start;t->pending=false;
    t->child_wall=0;
    s->active=best;s->cursor=(best+1u)%s->count;s->dispatches++;
    if(previous!=NR_IDLE)s->checkpoints++;
    bool ok=t->step(t->arg);uint32_t elapsed=s->clock()-start;
    t->runs++;t->wall_cycles+=elapsed;if(elapsed>t->max_wall)t->max_wall=elapsed;
    t->own_wall_cycles+=elapsed>=t->child_wall?elapsed-t->child_wall:0u;
    if(previous==NR_IDLE)s->root_wall_cycles+=elapsed;
    else s->task[previous].child_wall+=elapsed;
    s->active=previous;
    if(!ok){t->failures++;t->enabled=false;t->pending=false;return -1;}
    return 1;
}
#endif
