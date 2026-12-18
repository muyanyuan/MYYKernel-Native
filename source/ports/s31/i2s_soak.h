#ifndef MYY_I2S_SOAK_H
#define MYY_I2S_SOAK_H
#include "i2s_model.h"
#include "i2s_rates.h"
static inline bool myy_soak_valid(unsigned hz,unsigned measured,unsigned eof,uint32_t ticks,
                                  bool timer_ok,unsigned seqerr,unsigned bad,bool hung,uint32_t raw){
    unsigned expect=hz/MYY_I2S_FRAMES;
    return hz&&timer_ok&&ticks>=MYY_I2S_REF_HZ&&ticks<=MYY_I2S_REF_HZ+16000u&&
        eof>0&&eof>= (expect>2u?expect-2u:1u)&&eof<=expect+2u&&!seqerr&&!bad&&!hung&&
        !(raw&MYY_I2S_ERR_MASK)&&myy_rate_match(measured,hz,2u);
}
#endif
