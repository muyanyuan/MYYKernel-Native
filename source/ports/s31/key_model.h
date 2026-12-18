#ifndef MYY_KEY_MODEL_H
#define MYY_KEY_MODEL_H
#include <stdbool.h>
#include <stdint.h>
enum {KEY_NONE,KEY_UP_SHORT,KEY_DOWN_SHORT,KEY_UP_LONG,KEY_DOWN_LONG,KEY_BOTH};
typedef struct {bool raw,stable,initial,up,down,combo,long_sent;uint32_t change,started;} myy_keys;
static inline void myy_keys_init(myy_keys *k,bool down,uint32_t now){*k=(myy_keys){.raw=down,.stable=down,.initial=down,.down=down,.change=now,.started=now};}
/* PMU edges are already debounced; GPIO61 requires 15ms stable. A chord
 * suppresses single events unless a long event has already been emitted. */
static inline unsigned myy_keys_step_for(myy_keys *k,unsigned irq,bool raw,uint32_t now,unsigned up_ms){
    bool prev_up=k->up,prev_down=k->down;
    if(raw!=k->raw){k->raw=raw;k->change=now;}
    if((uint32_t)(now-k->change)>=15)k->stable=k->raw;
    k->down=k->stable;
    if(irq&2u)k->up=true;
    if(irq&1u)k->up=false;
    if(k->initial){if(!k->down&&!k->up)k->initial=false;return KEY_NONE;}
    bool was=prev_up||prev_down,held=k->up||k->down;
    if(!was&&held){k->started=now;k->combo=false;k->long_sent=false;}
    if((k->up&&k->down)||((irq&2u)&&prev_down)||(prev_up&&k->down))k->combo=true;
    if(!was&&!held&&(irq&3u)==3u)return KEY_UP_SHORT;
    /* Ignore PMU SHORT/LONG summary bits: edge events own the semantics. */
    if(was&&!held){unsigned ev=k->combo?KEY_BOTH:k->long_sent?KEY_NONE:prev_up?KEY_UP_SHORT:KEY_DOWN_SHORT; k->combo=false;k->long_sent=false;return ev;}
    if(held&&!k->combo&&!k->long_sent&&(uint32_t)(now-k->started)>=(k->up?up_ms:600u)){k->long_sent=true;return k->up?KEY_UP_LONG:KEY_DOWN_LONG;}
    return KEY_NONE;
}
static inline unsigned myy_keys_step(myy_keys *k,unsigned irq,bool raw,uint32_t now){return myy_keys_step_for(k,irq,raw,now,1200u);}
#endif
