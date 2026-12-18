#ifndef MYY_MEMORY_RUNTIME_H
#define MYY_MEMORY_RUNTIME_H
#include "arena.h"
#include "service_sync.h"
/* Calls restricted to Core0 foreground. No ISR or Core1 allocation yet. */
typedef enum {MYY_RAM_INTERNAL, MYY_RAM_EXTERNAL} myy_ram_region;
bool myy_mem_take(myy_ram_region,mya_owner,uint32_t,uint32_t,mya_handle*,void**);
bool myy_mem_put(myy_ram_region,mya_handle);
/* Both harts foreground only, after successful boot qualification.
 * NS_AGAIN means lock busy; retry at safe point. NS_INVALID is failure. */
ns_result myy_mem_shared_take(myy_ram_region,mya_owner,uint32_t,uint32_t,mya_handle*,void**);
ns_result myy_mem_shared_put(myy_ram_region,mya_handle);
void myy_mem_report(void);
#endif
