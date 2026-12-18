#ifndef MYY_MP3_FPU_GATE_H
#define MYY_MP3_FPU_GATE_H
#include <stdbool.h>
/* Only Core0 foreground, before opening the real decoder. */
bool myy_mp3_fpu_check(void);
#endif
