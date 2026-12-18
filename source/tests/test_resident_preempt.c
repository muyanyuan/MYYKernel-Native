/* Directly exercise the new hardware-independent frame-selection logic. */
#include <assert.h>
#include <stdio.h>
#include "resident_preempt.h"
int main(void){
    nk_frame root={0},a={0},b={0};myy_rp_schedule s;myy_rp_worker w[2]={{0}};
    myy_rp_init(&s);s.task[0]=&a;s.task[1]=&b;
    assert(myy_rp_tick(&s,&root,w)==0&&s.root==&root);
    for(unsigned n=0;n<MYY_RP_SLICES;n++){
        unsigned id=n%2;assert(s.current==id);w[id].loops+=10;
        assert(myy_rp_tick(&s,id?&b:&a,w)==(n+1==MYY_RP_SLICES?MYY_RP_ROOT:(id^1u)));
    }
    assert(!s.error&&s.slices==8&&s.switches==7&&s.visits[0]==4&&s.visits[1]==4);
    myy_rp_init(&s);w[0].loops=0;assert(myy_rp_tick(&s,&root,w)==0);
    assert(myy_rp_tick(&s,&a,w)==MYY_RP_ROOT&&s.error==2);
    myy_rp_init(&s);w[0].loops=10;w[0].error=1;assert(myy_rp_tick(&s,&root,w)==0);
    assert(myy_rp_tick(&s,&a,w)==MYY_RP_ROOT&&s.error==2);
    puts("PASS bounded resident frame scheduler: alternating 8 slices, root restore, stalled worker and register fault");
}
