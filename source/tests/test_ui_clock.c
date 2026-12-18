#include <assert.h>
#include <stdio.h>
#include "ui_clock.h"
int main(void){
    myy_ui_clock c; uint32_t now=0xffff0000u;
    myy_ui_clock_init(&c,now);
    for(unsigned i=1;i<=180000;i++){
        now+=3200000u; /* 10 ms, repeated wraps over 30 minutes */
        assert(myy_ui_clock_update(&c,now)==i*10u);
    }
    now+=319999u;assert(myy_ui_clock_update(&c,now)==1800000u);
    now++;assert(myy_ui_clock_update(&c,now)==1800001u);
    c.ms=0xffffffffu; now+=320000u;
    assert(myy_ui_clock_update(&c,now)==0u);
    puts("PASS persistent UI clock: 30 minutes, repeated cycle wraps, fractional cycles, ms wrap");
}
