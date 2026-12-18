#include "native.h"
void nk_init(nk_sched *s,uint64_t now){*s=(nk_sched){0};s->current=NK_IDLE;s->now=now;}
int nk_add(nk_sched*s,nk_class cls,uint32_t p,uint32_t b,uint32_t d,nk_frame*f){
    if(cls>NK_SERVICE||!p||!b||b>d||d>p||!f||s->now>UINT64_MAX-p)return -1;
    for(int i=0;i<NK_MAX;i++)if(s->t[i].state==NK_UNUSED){
        s->t[i]=(nk_task){.state=NK_READY,.cls=cls,.period=p,.budget=b,.remaining=b,.rel_deadline=d,.release=s->now,.deadline=s->now+d,.frame=f,.jobs=1,.unfinished=1};return i;}
    return -1;
}
static void miss(nk_task*t,uint64_t now){if(!t->reported&&now>=t->deadline){t->misses++;t->reported=1;}}
int nk_dispatch(nk_sched*s,uint64_t now,nk_event ev){
    if(now<s->now)now=s->now;
    int old=s->current;
    if(old>=0){nk_task*t=&s->t[old];uint64_t delta=now-s->now;t->runtime+=delta;
        if(delta>=t->remaining)t->remaining=0;else t->remaining-=(uint32_t)delta;
        /* Completion exactly at deadline is on time. */
        if(ev==NK_WAIT_PERIOD||ev==NK_EXIT||ev==NK_WAIT_EVENT){if(now>t->deadline)miss(t,now);t->unfinished=0;t->blocked=ev==NK_WAIT_EVENT;t->state=ev==NK_EXIT?NK_DONE:NK_WAIT;}
        else {miss(t,now);if(!t->remaining){t->throttles++;t->state=NK_WAIT;}else t->state=NK_READY;}
    }
    s->now=now;
    for(int i=0;i<NK_MAX;i++){
        nk_task*t=&s->t[i];if(t->state==NK_UNUSED||t->state==NK_DONE)continue;
        if(t->unfinished)miss(t,now);
        if(now-t->release>=t->period){
            uint64_t periods=(now-t->release)/t->period;
            /* Skip stale releases, do not accumulate unlimited backlog. */
            t->release+=periods*t->period;
            if(t->release>UINT64_MAX-t->period){t->state=NK_DONE;continue;}
            t->deadline=t->release+t->rel_deadline;t->remaining=t->budget;t->reported=0;t->unfinished=!t->blocked;t->jobs++;
            t->state=t->blocked?NK_WAIT:NK_READY;if(t->unfinished)miss(t,now);
        }
    }
    int best=NK_IDLE;
    for(unsigned j=0;j<NK_MAX;j++){
        int i=(int)((s->cursor+j)%NK_MAX);nk_task*t=&s->t[i];if(t->state!=NK_READY)continue;
        /* Audio band first; EDF among graphics/services; ties rotate. */
        if(best<0||(t->cls==NK_AUDIO&&s->t[best].cls!=NK_AUDIO)||
          ((t->cls==NK_AUDIO)==(s->t[best].cls==NK_AUDIO)&&t->deadline<s->t[best].deadline))best=i;
    }
    if(best>=0){s->t[best].state=NK_RUNNING;s->cursor=(unsigned)(best+1)%NK_MAX;}
    if(best!=old)s->switches++;
    return s->current=best;
}

int nk_wake(nk_sched*s,int id){
    if(id<0||id>=NK_MAX)return 0;
    nk_task*t=&s->t[id];if(t->state!=NK_WAIT||!t->blocked)return 0;
    t->blocked=0;t->unfinished=1;
    if(t->remaining)t->state=NK_READY;
    return 1;
}
