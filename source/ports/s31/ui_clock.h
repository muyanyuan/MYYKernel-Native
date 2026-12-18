#ifndef MYY_UI_CLOCK_H
#define MYY_UI_CLOCK_H
#include <stdint.h>
typedef struct {uint32_t last, ms, remainder;} myy_ui_clock;
/* Called at least once per 32-bit cycle wrap; unsigned subtraction is wrap safe.
 * 320 MHz verified by 0.09.1.1 independent XTAL timebase. */
static inline void myy_ui_clock_init(myy_ui_clock *c,uint32_t now){
    *c=(myy_ui_clock){.last=now};
}
static inline uint32_t myy_ui_clock_update(myy_ui_clock *c,uint32_t now){
    uint32_t delta=now-c->last;c->last=now;
    c->ms+=delta/320000u;
    uint32_t rem=c->remainder+delta%320000u;
    c->ms+=rem/320000u;c->remainder=rem%320000u;
    return c->ms;
}
#endif
