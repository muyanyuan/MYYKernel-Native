#ifndef MYY_TOUCH_RECOVER_H
#define MYY_TOUCH_RECOVER_H
#include <stdbool.h>
/* Open drain callbacks: true releases the line, never drives it high. */
typedef struct {
    void *ctx;
    void (*sda)(void *,bool);
    void (*scl_low)(void *);
    bool (*scl_high)(void *);
    bool (*sda_in)(void *);
    void (*delay)(void *);
} myy_bus_ops;
static inline bool myy_bus_clear(myy_bus_ops o,unsigned *pulses){
    *pulses=0;
    o.sda(o.ctx,true);
    o.delay(o.ctx);
    if(!o.scl_high(o.ctx))goto fail;
    if(o.sda_in(o.ctx))return true;
    for(unsigned i=0;i<9;i++){
        o.scl_low(o.ctx);
        if(!o.scl_high(o.ctx))goto fail;
        ++*pulses;
        if(o.sda_in(o.ctx))break;
    }
    /* Generate STOP with SDA low while SCL is low. */
    o.scl_low(o.ctx);
    o.sda(o.ctx,false);
    o.delay(o.ctx);
    if(!o.scl_high(o.ctx))goto fail;
    o.sda(o.ctx,true);
    o.delay(o.ctx);
    return o.sda_in(o.ctx);
fail:
    o.sda(o.ctx,true);
    (void)o.scl_high(o.ctx);
    return false;
}
#endif
