#ifndef MYY_DAC_RATE_H
#define MYY_DAC_RATE_H
#include "dac_model.h"
#define DAC_RATE_REG 0x01000bu
/* DS1155F2 section 7.1.7. Board uses 24.576 MHz direct XTAL.
 * No changes to power, MCLK, filter, gain, or volume during a rate change. */
static inline uint8_t myy_dac_rate_code(unsigned hz){
    const unsigned rates[]={32000,44100,48000,88200,96000,176400,192000,352800,384000};
    for(unsigned i=0;i<9;i++)if(rates[i]==hz)return (uint8_t)i;
    return 0xffu;
}
static inline bool myy_dac_rate_select(myy_dac_io io,myy_dac_report *r,unsigned hz){
    *r=(myy_dac_report){0};
    uint8_t code=myy_dac_rate_code(hz);
    if(code==0xffu)return false;
    if(!dac_expect(io,r,DAC_PWR,0xf6,0xff,&r->pwr)||
       !dac_expect(io,r,DAC_MUTE,0xef,0xff,&r->mute)||
       !dac_expect(io,r,DAC_VOL_A,0xff,0xff,&r->va)||
       !dac_expect(io,r,DAC_VOL_B,0xff,0xff,&r->vb)||
       !dac_expect(io,r,0x010006,0,7,&r->mclk)||
       !dac_expect(io,r,0x01000c,4,15,&r->len)||
       !dac_expect(io,r,0x040018,0x0c,0x1f,&r->asp)||
       !dac_expect(io,r,0x040019,0x0a,0x0f,&r->frame)||
       !dac_write_verify(io,r,DAC_RATE_REG,code,0x0f)||
       !dac_expect(io,r,DAC_RATE_REG,code,0x0f,&r->rate)||
       !dac_expect(io,r,DAC_PWR,0xf6,0xff,&r->pwr)||
       !dac_expect(io,r,DAC_MUTE,0xef,0xff,&r->mute))goto fail;
    r->ready=true;return true;
fail:
    io.reset(io.ctx,true);
    return false;
}
#endif
