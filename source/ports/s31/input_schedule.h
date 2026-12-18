#ifndef MYY_INPUT_SCHEDULE_H
#define MYY_INPUT_SCHEDULE_H
#include <stdbool.h>
#include <stdint.h>
/* Deadlines are minimum spacing, not catch-up counts. IRQ level is only
 * a hint: a stuck/missed edge cannot disable the periodic fallback. */
#define MYY_TOUCH_IDLE_MS 16u
#define MYY_TOUCH_ACTIVE_MS 8u
#define MYY_PMU_IDLE_MS 10u
#define MYY_PMU_ACTIVE_MS 5u
#define MYY_KEY_GPIO_MS 5u
static inline bool myy_input_due(uint32_t now,uint32_t last,unsigned interval){
    return (uint32_t)(now-last)>=interval;
}
static inline bool myy_touch_due(uint32_t now,uint32_t last,bool held,bool hint){
    return myy_input_due(now,last,(held||hint)?MYY_TOUCH_ACTIVE_MS:MYY_TOUCH_IDLE_MS);
}
static inline bool myy_pmu_due(uint32_t now,uint32_t last,bool held){
    return myy_input_due(now,last,held?MYY_PMU_ACTIVE_MS:MYY_PMU_IDLE_MS);
}
/* One report slice per root turn; no catch-up burst and no advancement
 * while media work owns the foreground. Call after input polling. */
static inline unsigned myy_input_report_take(bool idle,uint32_t now,uint32_t *last,unsigned *phase,unsigned count){
    if(!idle||!count)return 0;
    if(!*phase){if(!myy_input_due(now,*last,5000u))return 0;*last=now;*phase=1u;}
    unsigned step=*phase;
    *phase=step>=count?0u:step+1u;
    return step;
}
#endif
