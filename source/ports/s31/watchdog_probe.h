#ifndef MYY_WATCHDOG_PROBE_H
#define MYY_WATCHDOG_PROBE_H
#include <stdint.h>
#include "soc/soc.h"
#include "soc/rtc_wdt_reg.h"
/* S31 rwdt_ll.h: unlock, feed, lock. Keep original timeout and stages.
 * Core0 only. Never call from timer IRQ or failure/halt path. */
static inline void myy_rwdt_feed(void){
    REG_WRITE(RTC_WDT_WPROTECT_REG,0x50D83AA1u);
    __asm__ volatile("fence iorw,iorw":::"memory");
    REG_WRITE(RTC_WDT_FEED_REG,RTC_WDT_FEED);
    __asm__ volatile("fence iorw,iorw":::"memory");
    REG_WRITE(RTC_WDT_WPROTECT_REG,0);
    __asm__ volatile("fence iorw,iorw":::"memory");
}
#endif
