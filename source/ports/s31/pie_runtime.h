#ifndef MYY_PIE_RUNTIME_H
#define MYY_PIE_RUNTIME_H
#include "thread.h"
uint32_t myy_pie_poll(nt_sched *,void *,void *,size_t);
void myy_pie_report(void);
/* 0 pending, 1 fully qualified, 2 failed or IRQ not observed. */
unsigned myy_pie_result(void);
#endif
