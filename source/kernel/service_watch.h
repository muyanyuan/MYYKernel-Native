#ifndef MYY_SERVICE_WATCH_H
#define MYY_SERVICE_WATCH_H
#include <stdint.h>
#include <stdbool.h>
/* Boot probe only, 320 MHz. All differences are unsigned modulo 2^32;
 * total deadline is shorter than one wrap. Caller must poll before one wrap. */
#define NS_WATCH_STALL_CYCLES 640000000u
#define NS_WATCH_TOTAL_CYCLES 2560000000u
#define NS_WATCH_FEED_CYCLES 32000000u
typedef struct {uint32_t start,last,iteration,step,polls,h,last_feed;} ns_probe_watch;
static inline void ns_watch_init(ns_probe_watch *w,uint32_t now,unsigned h){
    *w=(ns_probe_watch){now,now,UINT32_MAX,UINT32_MAX,0,h,now};
}
static inline bool ns_watch_poll(ns_probe_watch *w,uint32_t now,uint32_t iteration,uint32_t step,unsigned *delay,bool *feed){
    *delay=0;*feed=false;
    if((uint32_t)(now-w->start)>NS_WATCH_TOTAL_CYCLES)return true;
    if(w->iteration!=iteration||w->step!=step){
        w->iteration=iteration;w->step=step;w->last=now;w->polls=0;
        if(!w->h&&(uint32_t)(now-w->last_feed)>=NS_WATCH_FEED_CYCLES){*feed=true;w->last_feed=now;}
    }else{
        if((uint32_t)(now-w->last)>NS_WATCH_STALL_CYCLES)return true;
        *delay=1u+w->h+((++w->polls>>3)&3u);
    }
    return false;
}
#endif
