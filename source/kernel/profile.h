#ifndef MYY_PROFILE_H
#define MYY_PROFILE_H
#include <stdbool.h>
#include <stdint.h>
/* Wall-cycle accounting, not power/idle residency. A completed root callback
 * is counted once, including nested callbacks and IRQs. Sample on owner hart
 * only, at dispatch boundaries. Clock must be sampled at least once per wrap. */
typedef struct {uint32_t start;uint64_t root;bool ready;} myy_profile_window;
static inline unsigned myy_profile_permille(uint64_t n,uint64_t d){
    if(!d)return 0;
    if(n>=d)return 1000;
    return (unsigned)(n*1000u/d);
}
static inline void myy_profile_init(myy_profile_window *p,uint32_t now,uint64_t root){
    *p=(myy_profile_window){now,root,true};
}
static inline bool myy_profile_sample(myy_profile_window *p,uint32_t now,uint64_t root,uint32_t min_cycles,unsigned *value){
    if(!p->ready){myy_profile_init(p,now,root);return false;}
    uint32_t elapsed=now-p->start;
    if(elapsed<min_cycles||!elapsed)return false;
    uint64_t delta=root-p->root;
    myy_profile_init(p,now,root);
    if(delta>elapsed)return false; /* inconsistent snapshot; never fabricate load */
    *value=myy_profile_permille(delta,elapsed);return true;
}
static inline uint64_t myy_profile_exclusive(uint64_t wall,uint64_t overlap){return wall>=overlap?wall-overlap:0;}
#endif
