#include <assert.h>
#include <stdio.h>
#include "ui_desktop.h"
int main(void){
 myy_keys k;myy_keys_init(&k,false,0);
 assert(!myy_keys_step(&k,2,false,10));assert(myy_keys_step(&k,1,false,100)==KEY_UP_SHORT);assert(!myy_keys_step(&k,8,false,110));
 assert(!myy_keys_step(&k,0,true,200));assert(!myy_keys_step(&k,0,false,205));assert(!myy_keys_step(&k,0,true,210));assert(!myy_keys_step(&k,0,true,225));assert(!myy_keys_step(&k,0,false,300));assert(myy_keys_step(&k,0,false,315)==KEY_DOWN_SHORT);
 assert(!myy_keys_step(&k,0,true,400));assert(!myy_keys_step(&k,0,true,415));assert(myy_keys_step(&k,0,true,1015)==KEY_DOWN_LONG);assert(!myy_keys_step(&k,0,false,1100));assert(!myy_keys_step(&k,0,false,1115));
 assert(!myy_keys_step(&k,2,false,1200));assert(!myy_keys_step(&k,0,true,1220));assert(!myy_keys_step(&k,0,true,1235));assert(!myy_keys_step(&k,1,true,1300));assert(!myy_keys_step(&k,0,false,1400));assert(myy_keys_step(&k,0,false,1415)==KEY_BOTH);
 assert(!myy_keys_step(&k,2,false,1500));assert(myy_keys_step(&k,0,false,2700)==KEY_UP_LONG);assert(!myy_keys_step(&k,1,false,2800));
 myy_keys_init(&k,true,0);assert(!myy_keys_step(&k,0,true,2000));assert(!myy_keys_step(&k,0,false,2010));assert(!myy_keys_step(&k,0,false,2025));
 myy_desktop d;myy_desktop_init(&d);myy_desktop_key(&d,KEY_UP_SHORT,UINT32_MAX-100);assert(d.volume==16);assert(myy_desktop_snapshot(&d,10).key==KEY_UP_SHORT);assert(!myy_desktop_snapshot(&d,1200).key);
 for(unsigned i=0;i<40;i++){myy_desktop_key(&d,KEY_UP_SHORT,2000);}assert(d.volume==30);for(unsigned i=0;i<5;i++){myy_desktop_key(&d,KEY_DOWN_LONG,2000);}assert(!d.volume);
 puts("PASS native keys debounce, shorts, longs, chord, boot hold, volume bounds and wrap");
}
