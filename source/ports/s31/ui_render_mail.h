#ifndef MYY_UI_RENDER_MAIL_H
#define MYY_UI_RENDER_MAIL_H
#include <stdatomic.h>
#include "ui_wm.h"
#include "ui_desktop.h"
/* Single producer (input hart), single consumer (display hart).
 * No payload access until acquire of the matching state. A timed-out
 * producer must NEVER recycle the mailbox or any DMA buffers. */
enum { MYY_RENDER_EMPTY, MYY_RENDER_READY, MYY_RENDER_BUSY, MYY_RENDER_DONE, MYY_RENDER_FAIL };
typedef struct {
    unsigned frames,flush,expanded,dual,enabled,edges,misses,fallback,merged,split,over_period;
    unsigned planned,unfit,late,overrun;
    uint32_t period,batch_max,phase_max,budget_max,render_max,job_max;
} myy_render_stats;
typedef struct {
    _Atomic unsigned state;
    myy_wm_scene scene;
    myy_desktop_scene desktop;
    uint32_t ms;
    myy_render_stats result;
} myy_render_mail;
static inline bool myy_render_submit(myy_render_mail *m,myy_wm_scene s,uint32_t ms){
    if(atomic_load_explicit(&m->state,memory_order_acquire)!=MYY_RENDER_EMPTY)return false;
    m->scene=s;m->ms=ms;
    atomic_store_explicit(&m->state,MYY_RENDER_READY,memory_order_release);return true;
}
static inline bool myy_render_take(myy_render_mail *m,myy_wm_scene *s,uint32_t *ms){
    if(atomic_load_explicit(&m->state,memory_order_acquire)!=MYY_RENDER_READY)return false;
    *s=m->scene;*ms=m->ms;
    atomic_store_explicit(&m->state,MYY_RENDER_BUSY,memory_order_release);return true;
}
static inline bool myy_desktop_submit(myy_render_mail *m,myy_desktop_scene s,uint32_t ms){
    if(atomic_load_explicit(&m->state,memory_order_acquire)!=MYY_RENDER_EMPTY)return false;
    m->desktop=s;m->ms=ms;
    atomic_store_explicit(&m->state,MYY_RENDER_READY,memory_order_release);return true;
}
static inline bool myy_desktop_take(myy_render_mail *m,myy_desktop_scene *s,uint32_t *ms){
    if(atomic_load_explicit(&m->state,memory_order_acquire)!=MYY_RENDER_READY)return false;
    *s=m->desktop;*ms=m->ms;
    atomic_store_explicit(&m->state,MYY_RENDER_BUSY,memory_order_release);return true;
}
static inline void myy_render_finish(myy_render_mail *m,myy_render_stats result,bool ok){
    m->result=result;atomic_store_explicit(&m->state,ok?MYY_RENDER_DONE:MYY_RENDER_FAIL,memory_order_release);
}
static inline bool myy_render_collect(myy_render_mail *m,myy_render_stats *result){
    if(atomic_load_explicit(&m->state,memory_order_acquire)!=MYY_RENDER_DONE)return false;
    *result=m->result;atomic_store_explicit(&m->state,MYY_RENDER_EMPTY,memory_order_release);return true;
}
#endif
