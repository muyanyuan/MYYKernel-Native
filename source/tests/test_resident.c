#include "resident.h"
#include <assert.h>
#include <stdio.h>
#include <limits.h>
static uint32_t tick;
static uint32_t clock_now(void){return tick;}
typedef struct {nr_sched *s;unsigned id,other;unsigned runs;bool fail;} job;
static bool work(void *p){job *j=p;j->runs++;tick+=10;return !j->fail;}
static bool ui(void *p){job *j=p;j->runs++;tick+=20;
    assert(j->s->active==j->id);
    assert(nr_post(j->s,j->other));assert(nr_run(j->s)==1);
    assert(j->s->active==j->id);assert(nr_run(j->s)==0);
    tick+=20;return !j->fail;
}
int main(void){
    nr_sched s;nr_init(&s,clock_now);job audio={.s=&s},input={.s=&s},render={.s=&s};
    assert(nr_add(&s,0,work,&audio)==0);assert(nr_add(&s,1,ui,&input)==1);assert(nr_add(&s,1,work,&render)==2);
    input.id=1;input.other=0;tick=UINT32_MAX-5;
    assert(!nr_post(&s,NR_MAX));assert(nr_run(&s)==0);
    assert(nr_post(&s,1)&&nr_post(&s,0)&&nr_post(&s,0)&&nr_post(&s,2));
    assert(nr_run(&s)==1&&audio.runs==1&&input.runs==0&&s.task[0].max_wall==10&&s.task[0].merges==1);
    assert(nr_run(&s)==1&&input.runs==1&&audio.runs==2&&render.runs==0&&s.active==NR_IDLE);
    assert(s.root_wall_cycles==60);
    assert(s.task[0].own_wall_cycles==20&&s.task[1].own_wall_cycles==40); /* audio 10 + UI including nested audio 50 */
    assert(s.checkpoints==1&&s.task[1].max_wall==50&&s.task[0].max_gap==30&&s.task[1].max_wait==10);
    assert(nr_run(&s)==1&&render.runs==1&&nr_run(&s)==0);
    for(unsigned n=0;n<100000;n++){
        assert(nr_post(&s,0)&&nr_post(&s,1)&&nr_run(&s)==1&&nr_run(&s)==1);
        assert(s.active==NR_IDLE&&nr_run(&s)==0);tick+=5;
    }
    assert(audio.runs==200002&&input.runs==100001&&s.checkpoints==100001);
    assert(s.task[0].own_wall_cycles+s.task[1].own_wall_cycles+s.task[2].own_wall_cycles==s.root_wall_cycles);
    render.fail=true;assert(nr_post(&s,2)&&nr_run(&s)==-1&&!nr_post(&s,2)&&s.task[2].failures==1);
    assert(s.active==NR_IDLE&&nr_run(&s)==0);
    /* Independent hart owner state; ready jobs never migrate. */
    nr_sched other;nr_init(&other,clock_now);job display={.s=&other};
    assert(nr_add(&other,1,work,&display)==0);assert(nr_post(&other,0)&&nr_run(&s)==0&&nr_run(&other)==1);
    assert(display.runs==1&&s.task[0].runs==200002);
    for(unsigned i=1;i<NR_MAX;i++)assert(nr_add(&other,1,work,&display)==(int)i);
    assert(nr_add(&other,1,work,&display)==-1);
    /* Equal priority jobs rotate when both pending, even if one reposts. */
    for(unsigned i=0;i<NR_MAX;i++)assert(nr_post(&other,i));
    assert(nr_run(&other)==1);assert(other.task[0].runs==2);
    assert(nr_run(&other)==1&&other.task[1].runs==1);
    assert(nr_post(&other,1));assert(nr_run(&other)==1&&other.task[2].runs==1);
    puts("PASS resident scheduler: 100000 iterations, priority, safe-point nesting, wrap, merge, failure, owner isolation, capacity, fairness");
}
