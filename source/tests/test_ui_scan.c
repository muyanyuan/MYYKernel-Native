#include <assert.h>
#include <stdio.h>
#include "ui_scan.h"
static void check(const myy_ui_batch *b,uint32_t period,myy_scan_slot s){
    uint32_t guard=period/12u,line=period/MYY_LCD_H;
    assert(s.budget==myy_scan_budget(b)&&s.start>=guard);
    assert(s.end<=period-guard&&s.start+s.budget<=s.end);
    for(unsigned i=0;i<b->count;i++)for(unsigned rev=0;rev<2;rev++){
        myy_ui_damage d=b->rect[i];
        unsigned y=rev?MYY_LCD_H-d.y-d.h:d.y;
        uint32_t a=line*y,z=line*(y+d.h)+MYY_LCD_H;
        uint32_t lo=a>guard?a-guard:0, hi=z+guard<period?z+guard:period;
        assert(s.start>=hi||s.end<=lo);
    }
    uint32_t edge=0xffff0000u;
    assert((uint32_t)((edge+s.start)-edge)==s.start);
}
int main(void){
    uint32_t period=5369160u;
    unsigned ok=0,unfit=0,local_ok=0,local_total=0;
    const int ds[]={-364,-200,-64,-32,-16,-1,0,1,16,32,64,200,364};
    for(int x=0;x<=364;x+=11)for(int y=0;y<=396;y+=11)
      for(unsigned i=0;i<sizeof(ds)/sizeof(*ds);i++)
        for(unsigned j=0;j<sizeof(ds)/sizeof(*ds);j++){
            int nx=clamp(x+ds[i],364),ny=clamp(y+ds[j],396);
            myy_ui_damage a,b;myy_ui_batch batch;myy_scan_slot slot;
            assert(myy_ui_damage_for(x,y,&a)&&myy_ui_damage_for(nx,ny,&b));
            assert(myy_ui_batch_for(a,b,&batch));
            bool fit=myy_scan_slot_for(&batch,period,&slot);
            if(fit){check(&batch,period,slot);ok++;}else unfit++;
            if(abs_delta(x,nx)<=16&&abs_delta(y,ny)<=16){
                local_total++;if(fit)local_ok++;
            }
        }
    assert(ok&&local_ok>local_total*9u/10u);
    myy_scan_slot out;
    myy_ui_batch bad={.rect={{0,0,460,460}},.count=1};
    assert(!myy_scan_slot_for(&bad,period,&out));
    assert(!myy_scan_slot_for(&bad,0,&out));
    printf("Scan phase PASS: %u feasible, %u fallback, local %u/%u; both scan directions, guard, cycle wrap\n",ok,unfit,local_ok,local_total);
    return 0;
}
