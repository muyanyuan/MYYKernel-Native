#ifndef MYY_POWER_MODEL_H
#define MYY_POWER_MODEL_H
#include <stdbool.h>
#include "key_model.h"
enum {PANEL_IDLE,PANEL_SLEEP,PANEL_WAKE,PANEL_DONE,PANEL_FAIL};
enum {POWER_IGNORE,POWER_VOLUME,POWER_MEDIA,POWER_TOGGLE,POWER_SHUTDOWN};
typedef struct {bool asleep,target,inflight,shutdown;} myy_power;
static inline bool myy_power_blocked(const myy_power *p){return p->asleep||p->inflight||p->target!=p->asleep||p->shutdown;}
static inline unsigned myy_power_key(myy_power *p,unsigned key){
    if(p->inflight||p->shutdown||p->target!=p->asleep)return POWER_IGNORE;
    if(key==KEY_BOTH){p->target=!p->asleep;return POWER_TOGGLE;}
    if(key==KEY_UP_LONG){p->shutdown=true;p->target=true;return POWER_SHUTDOWN;}
    if(key==KEY_UP_SHORT||key==KEY_DOWN_SHORT||key==KEY_DOWN_LONG)return p->asleep?POWER_MEDIA:POWER_VOLUME;
    return POWER_IGNORE;
}
static inline unsigned myy_power_begin(myy_power *p){
    if(p->inflight||p->target==p->asleep)return PANEL_IDLE;
    p->inflight=true;return p->target?PANEL_SLEEP:PANEL_WAKE;
}
static inline void myy_power_complete(myy_power *p){if(p->inflight){p->asleep=p->target;p->inflight=false;}}
#endif
