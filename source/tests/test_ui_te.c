#include <assert.h>
#include <stdio.h>
#include "ui_te.h"
static bool covers(myy_ui_damage a,myy_ui_damage b){
    return a.x<=b.x && a.y<=b.y && a.x+a.w>=b.x+b.w && a.y+a.h>=b.y+b.h;
}
static bool valid(myy_ui_damage d){
    unsigned n;
    return d.w&&d.h&&!( (d.x|d.y|d.w|d.h)&1u) &&
        d.x+d.w<=MYY_LCD_W&&d.y+d.h<=MYY_LCD_H&&
        !(d.w*2u&31u)&&d.w*d.h*2u<=MYY_UI_BATCH_BYTES&&
        myy_lcd_dma_count(d.w*d.h*2u,&n);
}
int main(void){
    myy_te_edge e={0};
    assert(!myy_te_rising(&e,true));
    assert(!myy_te_rising(&e,true));
    assert(!myy_te_rising(&e,false));
    assert(myy_te_rising(&e,true));
    assert(!myy_te_rising(&e,true));
    assert(!myy_te_rising(&e,false));
    assert(myy_te_rising(&e,true));
    uint32_t start=0xffff0000u;
    assert(!myy_te_timeout(start,start+MYY_TE_TIMEOUT_CYCLES-1));
    assert(myy_te_timeout(start,start+MYY_TE_TIMEOUT_CYCLES));
    assert(myy_te_period_valid(5000000u));
    assert(!myy_te_period_valid(0u));
    assert(!myy_te_period_valid(12000001u));
    unsigned cases=0,merged=0,split=0;
    int dx[]={-364,-101,-17,-2,-1,0,1,2,17,101,364};
    int dy[]={-396,-100,-17,-2,-1,0,1,2,17,100,396};
    for(int x=0;x<=364;x+=7)for(int y=0;y<=396;y+=7)
      for(unsigned i=0;i<sizeof(dx)/sizeof(*dx);i++)
      for(unsigned j=0;j<sizeof(dy)/sizeof(*dy);j++){
        int nx=clamp(x+dx[i],364),ny=clamp(y+dy[j],396);
        myy_ui_damage a,b;myy_ui_batch batch;
        assert(myy_ui_damage_for(x,y,&a)&&myy_ui_damage_for(nx,ny,&b));
        assert(myy_ui_batch_for(a,b,&batch));
        assert(batch.count==1||batch.count==2);
        for(unsigned k=0;k<batch.count;k++)assert(valid(batch.rect[k]));
        if(batch.count==1){assert(covers(batch.rect[0],a)&&covers(batch.rect[0],b));merged++;}
        else{
          assert((covers(batch.rect[0],a)&&covers(batch.rect[1],b))||
                 (covers(batch.rect[0],b)&&covers(batch.rect[1],a)));
          assert(batch.rect[0].y<=batch.rect[1].y);split++;
        }
        cases++;
      }
    assert(merged&&split);
    printf("TE fresh edge and wrap timeout PASS; damage batches %u (%u merged, %u split)\n",cases,merged,split);
    return 0;
}
