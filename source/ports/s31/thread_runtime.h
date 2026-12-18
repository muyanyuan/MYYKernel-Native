#ifndef MYY_THREAD_RUNTIME_H
#define MYY_THREAD_RUNTIME_H
#include <stdint.h>
#include <stdbool.h>
/* Run at most one short qualification slice at a resident safe point.
 * Core0 starts after audio suite PASS; Core1 observes published start. */
uint32_t myy_thread_poll(unsigned hart,bool start);
void myy_thread_audio_window(uint32_t progress); /* Core0 only */
/* Publish final validated stream result (2=EOF/duration,4=cancel,other=fault). */
void myy_thread_audio_end(unsigned result,uint32_t completed); /* Core0 only, 384k only */
uint32_t myy_thread_audio_poll(void); /* Core1 safe point */
#endif
