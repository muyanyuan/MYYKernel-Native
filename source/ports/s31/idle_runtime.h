#ifndef MYY_IDLE_RUNTIME_H
#define MYY_IDLE_RUNTIME_H
#include <stdint.h>
#include <stdbool.h>
/* Foreground only. Core0 active audio always passes allow_wfi=false.
 * Core1 early=true returns after a single wake to recheck its mailbox. */
uint32_t myy_s31_wall_cycles(void);
void myy_s31_idle_wait(uint32_t us,bool allow_wfi,bool early);
/* Optional cap on early one-shot render waits, zero preserves legacy policy. */
void myy_s31_idle_wait_limit(uint32_t us,bool allow_wfi,bool early,uint32_t cap);
void myy_s31_idle_kick_render(void);
void myy_s31_idle_sample(uint32_t wall_now);
void myy_s31_idle_report(void);
void myy_s31_idle_report_step(unsigned step);
#endif
