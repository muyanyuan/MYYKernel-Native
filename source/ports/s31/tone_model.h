#ifndef MYY_TONE_MODEL_H
#define MYY_TONE_MODEL_H
#include "dac_model.h"
#define MYY_TONE_PEAK 0x04000000
#define MYY_TONE_PLAY_MS 450u
#define MYY_TONE_FRAMES 192u
#define MYY_TONE_BYTES (MYY_TONE_FRAMES*8u)
#define MYY_TONE_CTRL (0xc0000000u|(MYY_TONE_BYTES<<12)|MYY_TONE_BYTES)
#define MYY_TONE_MAX_LEVEL 60u
#define MYY_TONE_DEFAULT_LEVEL 12u
/* 1 kHz at 48kHz, four exact periods per immutable DMA block.
 * -30.1 dBFS peak; volume 0=mute, 1..60 = -59..0 dB (1 dB/step). No gain boost. */
static inline uint8_t myy_tone_volume(unsigned v){
    return v==0?0xffu:(uint8_t)(120u-2u*(v>MYY_TONE_MAX_LEVEL?MYY_TONE_MAX_LEVEL:v));
}
static inline int myy_tone_db(unsigned v){
    if(!v)return -128;
    unsigned lvl=v>MYY_TONE_MAX_LEVEL?MYY_TONE_MAX_LEVEL:v;
    return -(int)(MYY_TONE_MAX_LEVEL-lvl);
}
static const int32_t myy_tone_wave[48]={
0,8759464,17369052,25681450,33554432,40853288,47453133,53241041,
58117981,62000506,64822185,66534738,67108864,66534738,64822185,62000506,
58117981,53241041,47453133,40853288,33554432,25681450,17369052,8759464,
0,-8759464,-17369052,-25681450,-33554432,-40853288,-47453133,-53241041,
-58117981,-62000506,-64822185,-66534738,-67108864,-66534738,-64822185,-62000506,
-58117981,-53241041,-47453133,-40853288,-33554432,-25681450,-17369052,-8759464
};
static inline uint32_t myy_tone_sample(unsigned i){return (uint32_t)myy_tone_wave[i%48u];}
/* 0=left DMA slot, 1=right DMA slot, 2=both. Wire mapping is unverified. */
static inline uint32_t myy_tone_word(unsigned w,unsigned channel){
    return channel==2u||channel==(w&1u)?myy_tone_sample(w/2u):0u;
}
/* Explicit second tap within ten seconds; wrap-safe. */
static inline bool myy_tone_confirm(bool armed,uint32_t now,uint32_t since){
    return armed&&(uint32_t)(now-since)<=10000u;
}
static inline bool tone_domain(myy_dac_io io,myy_dac_report *r,uint8_t bits,bool off){
    /* Board's verified F6: only ASP/HP may be changed. Refuse unexpected
     * domain states rather than copying unrelated bits from a bad read. */
    uint8_t expected=bits==DAC_PDN_ASP?(off?0xb6u:0xf6u):(off?0xa6u:0xb6u);
    uint8_t next=off?(uint8_t)(expected|bits):(uint8_t)(expected&~bits);
    return dac_expect(io,r,DAC_PWR,expected,0xff,0)&&dac_write_verify(io,r,DAC_PWR,next,0xff);
}
static inline bool tone_raw(myy_dac_io io,myy_dac_report *r,uint32_t reg,uint8_t v){
    r->reg=reg;r->writes++;return io.write(io.ctx,reg,v);
}
/* All waits call a clock/DMA-aware wrapper on hardware. Verify digital
 * clock before opening ASP and again immediately before removing mute. */
static inline bool myy_tone_open_tier(myy_dac_io io,myy_dac_report *r,unsigned volume,
                                      bool (*clock_ok)(void *),unsigned tier){
    *r=(myy_dac_report){0};
    if(!volume||!clock_ok(io.ctx))goto fail;
    uint8_t class_h=myy_dac_class_h_for_tier(tier);
    uint8_t hp_out=myy_dac_hp_out_for_tier(tier);
    if(!dac_expect(io,r,DAC_PWR,DAC_PDN_GUARD,DAC_PDN_GUARD|DAC_PDN_XTAL,0)||
       !dac_write_verify(io,r,DAC_MUTE,0xef,0xff)||
       !dac_write_verify(io,r,DAC_VOL_A,0xff,0xff)||
       !dac_write_verify(io,r,DAC_VOL_B,0xff,0xff)||
       !dac_write_verify(io,r,DAC_CLASS_H_CTL,class_h,0x1f)||
       !dac_write_verify(io,r,DAC_HP_OUT_CTL_1,hp_out,0xfd)||
       !clock_ok(io.ctx)||
       !tone_raw(io,r,0x010010,0x99)||
       !tone_raw(io,r,0x080032,0x20)||
       !tone_domain(io,r,DAC_PDN_ASP,false)||
       !tone_domain(io,r,DAC_PDN_HP,false))goto fail;
    io.delay(io.ctx,12);
    if(!clock_ok(io.ctx)||
       !tone_raw(io,r,0x080032,0x00)||
       !tone_raw(io,r,0x010010,0x00)||
       !dac_write_verify(io,r,DAC_VOL_A,myy_tone_volume(volume),0xff)||
       !dac_write_verify(io,r,DAC_VOL_B,myy_tone_volume(volume),0xff)||
       !clock_ok(io.ctx)||
       !dac_write_verify(io,r,DAC_MUTE,0xec,0xff))goto fail;
    return true;
fail:
    io.reset(io.ctx,true);return false;
}
static inline bool myy_tone_open(myy_dac_io io,myy_dac_report *r,unsigned volume,
                                 bool (*clock_ok)(void *)){
    return myy_tone_open_tier(io,r,volume,clock_ok,0u);
}
static inline bool myy_tone_close(myy_dac_io io,myy_dac_report *r){
    *r=(myy_dac_report){0};
    if(!tone_raw(io,r,0x010010,0x99)||
       !tone_raw(io,r,0x080046,0x21)||
       !dac_write_verify(io,r,DAC_MUTE,0xef,0xff))goto fail;
    io.delay(io.ctx,150);
    /* DS1155 F1 sections 5.6/5.8: clear stale sticky status, unmask
     * PDN_DONE, power HP down, then wait for fresh completion before ASP. */
    uint8_t mask,status;bool done=false;
    if(!dac_read(io,r,0x0f0010,&mask)||
       !dac_read(io,r,0x0f0000,&status)||
       !dac_write_verify(io,r,0x0f0010,(uint8_t)(mask&0xfeu),0xff)||
       !tone_domain(io,r,DAC_PDN_HP,true))goto fail;
    for(unsigned i=0;i<40u;i++){
        if(!dac_read(io,r,0x0f0000,&status))goto fail;
        if(status&1u){done=true;break;}
        io.delay(io.ctx,5);
    }
    if(!done||!dac_write_verify(io,r,0x0f0010,mask,0xff))goto fail;
    if(!tone_domain(io,r,DAC_PDN_ASP,true)||
       !dac_write_verify(io,r,DAC_VOL_A,0xff,0xff)||
       !dac_write_verify(io,r,DAC_VOL_B,0xff,0xff)||
       !tone_raw(io,r,0x080046,0x20)||
       !tone_raw(io,r,0x010010,0x00)||
       !dac_expect(io,r,DAC_PWR,0xf6,0xff,0)||
       !dac_expect(io,r,DAC_MUTE,0xef,0xff,0))goto fail;
    return true;
fail:
    io.reset(io.ctx,true);return false;
}
#endif
