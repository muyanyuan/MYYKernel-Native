#ifndef MYY_I2S_MODEL_H
#define MYY_I2S_MODEL_H
#include <stdint.h>
#include <stdbool.h>
#define MYY_I2S_N 8u
#define MYY_I2S_FRAMES 256u
#define MYY_I2S_BYTES (MYY_I2S_FRAMES*8u)
#define MYY_I2S_CTRL (0xc0000000u|(MYY_I2S_BYTES<<12)|MYY_I2S_BYTES)
#define MYY_I2S_ERR_MASK 0x74u
/* S31 SDK: XTAL 40MHz / fixed 2.5 = 16MHz systimer. */
#define MYY_I2S_REF_HZ 16000000u
#define MYY_I2S_WINDOW_TICKS 1920000u
static inline unsigned myy_i2s_rate(unsigned edges,unsigned frames,uint32_t ticks){
    return edges>1&&ticks?(unsigned)((uint64_t)(edges-1)*frames*MYY_I2S_REF_HZ/ticks):0;
}
static inline unsigned myy_i2s_cpu_hz(uint32_t cycles,uint32_t ticks){
    return ticks?(unsigned)((uint64_t)cycles*MYY_I2S_REF_HZ/ticks):0;
}
static inline bool myy_i2s_rate_ok(unsigned hz){return hz>=47040u&&hz<=48960u;}
static inline bool myy_i2s_lr_ok(unsigned hz){return hz>=47904u&&hz<=48096u;}
#endif
