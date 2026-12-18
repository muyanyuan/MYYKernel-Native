#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "play_order.h"
static myy_play_order o;
static bool seen[ML_CAPACITY];
int main(void){
    const unsigned sizes[]={0,1,2,3,718,ML_CAPACITY};
    for(unsigned t=0;t<sizeof sizes/sizeof sizes[0];t++){
        unsigned n=sizes[t],start=n?n/2:0;
        po_shuffle(&o,n,start,0x1234+t);assert(o.count==n);
        if(!n){assert(po_move(&o,0,0,MYY_ORDER_SHUFFLE,1)==0);continue;}
        assert(o.item[0]==start);memset(seen,0,sizeof seen);unsigned cur=start;
        for(unsigned j=0;j<n;j++){assert(cur<n&&!seen[cur]);seen[cur]=true;unsigned predicted,old=o.cursor;uint32_t rng=o.rng;assert(po_next_auto(&o,cur,n,MYY_ORDER_SHUFFLE,&predicted)&&o.cursor==old&&o.rng==rng);cur=po_move(&o,cur,n,MYY_ORDER_SHUFFLE,1);assert(predicted==cur);}
        assert(cur==start);
        for(unsigned j=0;j<n;j++)cur=po_move(&o,cur,n,MYY_ORDER_SHUFFLE,-1);
        assert(cur==start);
        po_align(&o,n-1);assert(o.item[o.cursor]==n-1);
        assert(po_move(&o,n-1,n,MYY_ORDER_LOOP,1)==0);
    }
    unsigned next;assert(!po_next_auto(&o,2,3,MYY_ORDER_SEQUENCE,&next));assert(po_next_auto(&o,2,3,MYY_ORDER_LOOP,&next)&&next==0);assert(po_next_auto(&o,2,3,MYY_ORDER_ONE,&next)&&next==2);
    assert(!po_cross_next(&o,2,3,MYY_ORDER_SEQUENCE,&next));assert(!po_cross_next(&o,2,3,MYY_ORDER_ONE,&next));
    assert(!po_cross_next(&o,0,1,MYY_ORDER_LOOP,&next));assert(!po_cross_next(&o,0,3,MYY_ORDER_SHUFFLE,&next));
    for(unsigned n=2;n<=718;n+=4){po_shuffle(&o,n,n/2,0x123456u+n);unsigned cur=n/2;
        for(unsigned j=0;j<n*3;j++){unsigned cursor=o.cursor;uint32_t rng=o.rng;
            assert(po_cross_next(&o,cur,n,MYY_ORDER_SHUFFLE,&next)&&next!=cur);
            assert(o.cursor==cursor&&o.rng==rng); /* prepared/cancelled candidate never advances */
            unsigned want=po_move(&o,cur,n,MYY_ORDER_SHUFFLE,1);assert(want==next);
            po_align(&o,cur);po_align(&o,next);assert(o.item[o.cursor]==want);cur=next;
        }
    }
    puts("PASS shuffle continuous successor: non-mutating prepare, confirmed boundary commit equals normal EOF, no self or stale-state candidate");
    puts("PASS non-mutating automatic successor for all four modes");
    puts("PASS shuffle: empty/single/2/3/718/16384 tracks, no duplicates, wrap, reverse, direct selection");
}
