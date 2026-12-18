#include "native.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    nk_sched s;nk_frame f[2]={0};nk_init(&s,0);
    assert(nk_add(&s,NK_AUDIO,5,2,5,&f[0])==0);
    assert(nk_add(&s,NK_GRAPHICS,10,3,10,&f[1])==1);
    unsigned direct=0;
    for(unsigned ms=0;ms<=500;ms++){
        int old=s.current,next=nk_dispatch(&s,ms,NK_TICK);
        if(old==1&&next==0)direct++;
        if(next>=0)assert(s.t[next].frame==&f[next]);
    }
    assert(direct>0&&s.t[0].throttles&&s.t[1].throttles&&s.switches>10);
    printf("PASS boot timer schedule model: %u direct low-to-high transitions, original priority/budget, frame identities\n",direct);
}
