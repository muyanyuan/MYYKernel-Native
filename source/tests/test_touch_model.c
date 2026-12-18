#include <assert.h>
#include <stdio.h>
#include "touch_model.h"
int main(void){
  uint8_t b[7]={0,0,1,1,203,1,203}; myy_touch t;
  assert(myy_touch_decode(b,&t)&&t.down&&t.x==459&&t.y==459);
  b[4]=204;assert(!myy_touch_decode(b,&t));b[4]=203;
  b[2]=2;assert(!myy_touch_decode(b,&t));b[2]=0;assert(myy_touch_decode(b,&t)&&!t.down);
  myy_window w={.x=182,.y=198};
  assert(myy_window_update(&w,(myy_touch){true,200,220},0)==MY_DOWN&&w.drag);
  assert(myy_window_update(&w,(myy_touch){true,459,459},20)==MY_MOVE);
  assert(w.x==364&&w.y==396);
  assert(myy_window_update(&w,(myy_touch){true,0,0},40)==MY_MOVE&&w.x==0&&w.y==0);
  assert(myy_window_update(&w,(myy_touch){false,0,0},50)==MY_SWIPE&&!w.down);
  assert(myy_window_update(&w,(myy_touch){true,10,10},100)==MY_DOWN);
  assert(myy_window_update(&w,(myy_touch){false,10,10},200)==MY_TAP);
  assert(myy_window_update(&w,(myy_touch){true,10,10},300)==MY_DOWN);
  assert(myy_window_update(&w,(myy_touch){true,10,10},900)==MY_LONG);
  assert(myy_window_update(&w,(myy_touch){true,10,10},1000)==MY_NONE);
  assert(myy_window_update(&w,(myy_touch){false,10,10},1100)==MY_UP);
  puts("PASS CST820 decode, bounds, drag clamp, tap, long press, swipe, release");
}
