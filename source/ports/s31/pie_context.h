#ifndef MYY_PIE_CONTEXT_H
#define MYY_PIE_CONTEXT_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
/* 208 bytes of Q/QACC/UA, 5 XACC bytes, 2 control bytes, 9 pad. */
typedef struct { _Alignas(16) uint8_t bytes[224]; } myy_pie_image;
_Static_assert(sizeof(myy_pie_image)==224 && _Alignof(myy_pie_image)==16,"PIE frame");
unsigned myy_pie_state(void); /* Core1 only */
void myy_pie_enable(unsigned state);
void myy_pie_save(myy_pie_image *);
void myy_pie_load(const myy_pie_image *);
void myy_pie_add4(const uint32_t *,const uint32_t *,uint32_t *);
#endif
