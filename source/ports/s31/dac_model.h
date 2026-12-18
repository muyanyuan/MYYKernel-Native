#ifndef MYY_DAC_MODEL_H
#define MYY_DAC_MODEL_H
#include <stdbool.h>
#include <stdint.h>

/* V4.2 S31 CS43131: fixed board address, 24-bit MAP + 8-bit control.
 * Stage 0.09 deliberately NEVER powers ASP or HP, never unmutes,
 * never touches PMU rails or analog full-scale settings. */
#define MYY_DAC_ADDR 0x30u
#define DAC_PWR 0x020000u
#define DAC_PDN_ASP 0x40u
#define DAC_PDN_HP 0x10u
#define DAC_PDN_XTAL 0x08u
#define DAC_PDN_GUARD (DAC_PDN_ASP|DAC_PDN_HP)
#define DAC_MUTE 0x090003u
#define DAC_VOL_A 0x090002u
#define DAC_VOL_B 0x090001u
#define DAC_FILTER 0x090000u
#define DAC_HP_OUT_CTL_1 0x080000u
#define DAC_CLASS_H_CTL 0x0b0000u
#define DAC_HP_LOAD_1 0x0e0000u
#define DAC_HP_MEAS_LOAD_1 0x0e0003u
#define DAC_HP_MEAS_LOAD_2 0x0e0004u
#define DAC_HP_DC_STAT_1 0x0e000du
#define DAC_HP_DC_STAT_2 0x0e000eu
#define DAC_INT_STATUS_4 0x0f0003u
#define DAC_INT_MASK_4 0x0f0013u
#define MYY_DAC_FILTER_COUNT 5u
#define MYY_DAC_GAIN_COUNT 4u /* 0=AUTO, 1=LOW(1V), 2=MID(1.4V), 3=HIGH(2V) */
/* DS1155F2 7.5.1 PCM_PATH_SIG_CTL1: PCM_FILT_SEL[7:5], preserve bit1=1 (0x02). */
static inline uint8_t myy_dac_filter_reg(unsigned mode){
    return (uint8_t)(((mode<MYY_DAC_FILTER_COUNT?mode:0u)<<5)|0x02u);
}
static inline const char *myy_dac_filter_name(unsigned mode){
    static const char *const names[MYY_DAC_FILTER_COUNT]={
        "FAST LIN","SLOW LIN","FAST MIN","SLOW MIN","NOS"
    };
    return names[mode<MYY_DAC_FILTER_COUNT?mode:0u];
}
static inline const char *myy_dac_gain_name(unsigned mode){
    static const char *const names[MYY_DAC_GAIN_COUNT]={
        "AUTO","LOW 1V","MID 1.4V","HIGH 2V"
    };
    return names[mode<MYY_DAC_GAIN_COUNT?mode:0u];
}
/* Map measured DC impedance (Ohms) to CS43131 hv_seq tier (0=Low, 1=Mid, 2=High).
 * Open-circuit (>=1000 Ohm) or invalid (0) safely stays at Low tier 0. */
static inline unsigned myy_dac_impedance_tier(unsigned ohms){
    if(!ohms||ohms>=1000u||ohms<=50u)return 0u;
    if(ohms<=120u)return 1u;
    return 2u;
}
static inline uint8_t myy_dac_class_h_for_tier(unsigned tier){return tier?0x1eu:0x1cu;}
static inline uint8_t myy_dac_hp_out_for_tier(unsigned tier){return tier>=2u?0x30u:tier==1u?0x20u:0x10u;}
enum {DAC_RESET, DAC_ID, DAC_OFF_CHECK, DAC_SILENCE, DAC_XTAL,
      DAC_MCLK, DAC_ASP_CONFIG, DAC_FINAL, DAC_READY};
typedef struct {
    void *ctx;
    bool (*read)(void *,uint32_t,uint8_t *);
    bool (*write)(void *,uint32_t,uint8_t);
    void (*reset)(void *,bool); /* true = assert low */
    void (*delay)(void *,unsigned);
} myy_dac_io;
typedef struct {
    unsigned stage,reads,writes;
    uint32_t reg;
    uint8_t id[3],pwr,mclk,rate,len,asp,frame,mute,va,vb,filter;
    uint8_t expected,actual,mask;
    bool ready;
} myy_dac_report;
static inline void myy_dac_map(uint32_t reg,uint8_t b[4]){
    b[0]=(uint8_t)(reg>>16);b[1]=(uint8_t)(reg>>8);b[2]=(uint8_t)reg;b[3]=0;
}
static inline bool dac_read(myy_dac_io io,myy_dac_report *r,uint32_t reg,uint8_t *v){
    r->reg=reg;r->reads++;return io.read(io.ctx,reg,v);
}
static inline bool dac_expect(myy_dac_io io,myy_dac_report *r,uint32_t reg,uint8_t want,uint8_t mask,uint8_t *got){
    r->expected=want;r->mask=mask;r->actual=0;
    if(!dac_read(io,r,reg,&r->actual))return false;
    if(got)*got=r->actual;
    return (r->actual&mask)==(want&mask);
}
static inline bool dac_write_verify(myy_dac_io io,myy_dac_report *r,uint32_t reg,uint8_t v,uint8_t mask){
    r->reg=reg;r->expected=v;r->mask=mask;r->actual=0;r->writes++;
    return io.write(io.ctx,reg,v)&&dac_expect(io,r,reg,v,mask,0);
}
static inline bool myy_dac_init(myy_dac_io io,myy_dac_report *r){
    *r=(myy_dac_report){0};
    io.reset(io.ctx,true);io.delay(io.ctx,5);io.reset(io.ctx,false);io.delay(io.ctx,10);
    r->stage=DAC_ID;
    if(!dac_expect(io,r,0x010000,0x43,0xff,&r->id[0])||
       !dac_expect(io,r,0x010001,0x13,0xff,&r->id[1])||
       !dac_expect(io,r,0x010002,0x10,0xff,&r->id[2]))goto fail;
    r->stage=DAC_OFF_CHECK;
    if(!dac_expect(io,r,DAC_PWR,DAC_PDN_GUARD|DAC_PDN_XTAL,
                   DAC_PDN_GUARD|DAC_PDN_XTAL,&r->pwr))goto fail;
    r->stage=DAC_SILENCE;
    if(!dac_write_verify(io,r,DAC_MUTE,0xef,0xff)||
       !dac_write_verify(io,r,DAC_VOL_A,0xff,0xff)||
       !dac_write_verify(io,r,DAC_VOL_B,0xff,0xff))goto fail;
    r->stage=DAC_XTAL;
    if(!dac_write_verify(io,r,0x020052,0x04,0x0f))goto fail;
    /* Original V4.2 sequence reads sticky INT_STATUS1 before enabling XTAL. */
    uint8_t sticky;
    if(!dac_read(io,r,0x0f0000,&sticky))goto fail;
    if(!dac_write_verify(io,r,DAC_PWR,(uint8_t)(r->pwr&~DAC_PDN_XTAL),
                         DAC_PDN_GUARD|DAC_PDN_XTAL))goto fail;
    io.delay(io.ctx,10);
    r->stage=DAC_MCLK;
    if(!dac_write_verify(io,r,0x010006,0x00,0x07))goto fail;
    io.delay(io.ctx,1);
    r->stage=DAC_ASP_CONFIG;
    if(!dac_write_verify(io,r,0x01000b,0x02,0x0f)|| /* 48 kHz */
       !dac_write_verify(io,r,0x01000c,0x04,0x0f)|| /* 32-bit slots */
       !dac_write_verify(io,r,0x01000d,0x00,0xff)||
       !dac_write_verify(io,r,0x040018,0x0c,0x1f)||
       !dac_write_verify(io,r,0x040019,0x0a,0x0f)||
       !dac_write_verify(io,r,0x050000,0x00,0xff)||
       !dac_write_verify(io,r,0x050001,0x00,0xff)||
       !dac_write_verify(io,r,0x05000a,0x07,0x0f)||
       !dac_write_verify(io,r,0x05000b,0x0f,0x0f)||
       !dac_write_verify(io,r,0x090000,0x02,0xe7)||
       !dac_write_verify(io,r,0x090004,0x00,0x0f))goto fail;
    r->stage=DAC_FINAL;
    if(!dac_expect(io,r,DAC_PWR,DAC_PDN_GUARD,DAC_PDN_GUARD|DAC_PDN_XTAL,&r->pwr)||
       !dac_expect(io,r,0x010006,0,7,&r->mclk)||
       !dac_expect(io,r,0x01000b,2,15,&r->rate)||
       !dac_expect(io,r,0x01000c,4,15,&r->len)||
       !dac_expect(io,r,0x040018,0x0c,0x1f,&r->asp)||
       !dac_expect(io,r,0x040019,0x0a,0x0f,&r->frame)||
       !dac_expect(io,r,DAC_MUTE,0xef,0xff,&r->mute)||
       !dac_expect(io,r,DAC_VOL_A,0xff,0xff,&r->va)||
       !dac_expect(io,r,DAC_VOL_B,0xff,0xff,&r->vb)||
       !dac_expect(io,r,0x090000,2,0xe7,&r->filter))goto fail;
    r->stage=DAC_READY;r->ready=true;return true;
fail:
    io.reset(io.ctx,true); /* HP never enabled; leave device in hardware reset */
    return false;
}
#endif
