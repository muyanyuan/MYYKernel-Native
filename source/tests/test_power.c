#include <assert.h>
#include <stdio.h>
#include "power_model.h"
int main(void){
    myy_power p={0};
    for(unsigned i=0;i<10000;i++){
        assert(!myy_power_blocked(&p));assert(myy_power_key(&p,KEY_UP_SHORT)==POWER_VOLUME);
        assert(myy_power_key(&p,KEY_BOTH)==POWER_TOGGLE);assert(myy_power_blocked(&p));
        assert(myy_power_begin(&p)==PANEL_SLEEP);assert(myy_power_begin(&p)==PANEL_IDLE);
        assert(myy_power_key(&p,KEY_BOTH)==POWER_IGNORE);myy_power_complete(&p);
        assert(p.asleep&&myy_power_blocked(&p));assert(myy_power_key(&p,KEY_DOWN_SHORT)==POWER_MEDIA);
        assert(myy_power_key(&p,KEY_BOTH)==POWER_TOGGLE);assert(myy_power_begin(&p)==PANEL_WAKE);
        assert(myy_power_key(&p,KEY_UP_LONG)==POWER_IGNORE);myy_power_complete(&p);
        assert(!p.asleep&&!myy_power_blocked(&p));
    }
    assert(myy_power_key(&p,KEY_UP_LONG)==POWER_SHUTDOWN);assert(p.shutdown&&p.target);
    assert(myy_power_begin(&p)==PANEL_SLEEP);myy_power_complete(&p);assert(p.shutdown&&p.asleep);
    p.shutdown=false;assert(myy_power_key(&p,KEY_UP_LONG)==POWER_SHUTDOWN);assert(myy_power_begin(&p)==PANEL_IDLE);
    p.shutdown=false;assert(myy_power_key(&p,KEY_BOTH)==POWER_TOGGLE);assert(myy_power_begin(&p)==PANEL_WAKE);myy_power_complete(&p);
    myy_keys k;myy_keys_init(&k,false,0);
    assert(myy_keys_step_for(&k,2,false,100,900)==KEY_NONE);
    assert(myy_keys_step_for(&k,0,false,999,900)==KEY_NONE);
    assert(myy_keys_step_for(&k,0,false,1000,900)==KEY_UP_LONG);
    assert(myy_keys_step_for(&k,1,false,1001,900)==KEY_NONE);
    myy_keys_init(&k,false,0);k.up=true;k.initial=true;
    assert(myy_keys_step_for(&k,0,false,2000,1200)==KEY_NONE);
    assert(myy_keys_step_for(&k,1,false,2010,1200)==KEY_NONE);
    assert(myy_keys_step_for(&k,2,false,2020,1200)==KEY_NONE);
    assert(myy_keys_step_for(&k,0,false,3220,1200)==KEY_UP_LONG);
    puts("PASS power model 10000 sleep/wake cycles, in-flight blocking, shutdown ordering, 900ms key, boot hold guard");
}
