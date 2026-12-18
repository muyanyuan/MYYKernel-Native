#include <assert.h>
#include <stdio.h>
#include "input_schedule.h"
#include "s31_context.h"
int main(void){
    assert(!myy_touch_due(7,0,true,false));assert(myy_touch_due(8,0,true,false));
    assert(!myy_touch_due(15,0,false,false));assert(myy_touch_due(16,0,false,false));
    assert(myy_touch_due(8,0,false,true));assert(myy_touch_due(5,UINT32_MAX-2,true,false));
    assert(myy_pmu_due(9,UINT32_MAX,false));assert(!myy_pmu_due(9,0,false));
    for(unsigned step=1;step<=10;step++)for(unsigned active=0;active<2;active++){
        uint32_t start=UINT32_MAX-500,last=start,key=start;unsigned touch=0,pmu=0;
        for(unsigned elapsed=0;elapsed<=10000;elapsed+=step){uint32_t now=start+elapsed;
            if(myy_touch_due(now,last,active!=0,false)){assert(now-last>= (active?8u:16u));last=now;touch++;}
            if(myy_pmu_due(now,key,active!=0)){assert(now-key>=(active?5u:10u));key=now;pmu++;}
        }
        assert(touch<=10000/(active?8u:16u));assert(touch>=10000/((active?8u:16u)+step));
        assert(pmu<=10000/(active?5u:10u));
    }
    uint32_t last=UINT32_MAX-2500u,now=last+4999u;unsigned phase=0;
    assert(!myy_input_report_take(true,now,&last,&phase,29));
    now++;assert(!myy_input_report_take(false,now,&last,&phase,29));
    assert(myy_input_report_take(true,now,&last,&phase,29)==1);
    uint32_t started=last;
    for(unsigned n=2;n<=29;n++){
        now+=10;assert(!myy_input_report_take(false,now,&last,&phase,29));
        assert(phase==n&&last==started);
        assert(myy_input_report_take(true,now,&last,&phase,29)==n);
    }
    assert(!phase&&!myy_input_report_take(true,now,&last,&phase,29));
    now=started+50000u;assert(myy_input_report_take(true,now,&last,&phase,29)==1&&last==now);
    puts("PASS report deadline/wrap, one slice per call, deferral without advancing, no overdue catch-up burst");
    assert(sizeof(myy_s31_frame)==288);
    puts("PASS independent input deadlines, stuck/missed hint fallback, cadence bounds and time wrap; S31 F32 frame ABI");
}
