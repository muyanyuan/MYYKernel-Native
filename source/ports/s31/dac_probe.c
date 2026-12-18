/* Native GPIO open-drain I2C on the DAC-only S31 bus.
 * Slow, bounded control transactions; no RTOS or IDF I2C driver.
 * Core0 is the sole owner. */
#include <stdbool.h>
#include <stdint.h>
#include "soc/soc.h"
#include "soc/gpio_reg.h"
#include "soc/gpio_sig_map.h"
#include "soc/io_mux_reg.h"
#include "dac_model.h"
#include "dac_rate.h"
#include "tone_model.h"
#include "watchdog_probe.h"
extern void esp_rom_delay_us(uint32_t);
extern int esp_rom_printf(const char*,...);
#define SCL 54u
#define SDA 55u
#define RST 53u
static bool ready;
static unsigned selected_rate;
static inline uint32_t bit(unsigned p){return 1u<<(p-32);}
static void out(unsigned p,bool high){REG_WRITE(high?GPIO_OUT1_W1TS_REG:GPIO_OUT1_W1TC_REG,bit(p));}
static bool in(unsigned p){return (REG_READ(GPIO_IN1_REG)&bit(p))!=0;}
static void pad(unsigned p,uint32_t mux,bool od){
    REG_WRITE(GPIO_ENABLE1_W1TC_REG,bit(p));
    REG_CLR_BIT(mux,MCU_SEL_M|FUN_PU|FUN_PD|SLP_SEL);
    REG_SET_BIT(mux,(PIN_FUNC_GPIO<<MCU_SEL_S)|FUN_IE|(od?FUN_PU:0));
    if(od)REG_SET_BIT(GPIO_PIN0_REG+4*p,GPIO_PIN46_PAD_DRIVER);
    else REG_CLR_BIT(GPIO_PIN0_REG+4*p,GPIO_PIN46_PAD_DRIVER);
    REG_WRITE(GPIO_FUNC0_OUT_SEL_CFG_REG+4*p,SIG_GPIO_OUT_IDX|GPIO_FUNC36_OE_SEL);
    REG_WRITE(GPIO_ENABLE1_W1TS_REG,bit(p));
}
static void delay(void){esp_rom_delay_us(5);}
static bool clock_high(void){out(SCL,true);for(unsigned i=0;i<100;i++){if(in(SCL)){delay();return true;}delay();}return false;}
static void clock_low(void){out(SCL,false);delay();}
static bool start(void){out(SDA,true);delay();if(!clock_high()||!in(SDA))return false;out(SDA,false);delay();clock_low();return true;}
static bool stop(void){out(SDA,false);delay();bool ok=clock_high();out(SDA,true);delay();return ok&&in(SDA);}
static bool put(uint8_t v){
    for(unsigned i=0;i<8;i++){out(SDA,(v&0x80)!=0);delay();if(!clock_high())return false;clock_low();v<<=1;}
    out(SDA,true);delay();if(!clock_high())return false;bool ack=!in(SDA);clock_low();return ack;
}
static bool get(uint8_t *v){
    uint8_t b=0;out(SDA,true);delay();
    for(unsigned i=0;i<8;i++){if(!clock_high())return false;b=(uint8_t)((b<<1)|in(SDA));clock_low();}
    /* One byte only, NACK then STOP. */
    out(SDA,true);delay();if(!clock_high())return false;clock_low();*v=b;return true;
}
static bool map(uint32_t reg){
    uint8_t b[4];myy_dac_map(reg,b);
    return start()&&put(MYY_DAC_ADDR<<1)&&put(b[0])&&put(b[1])&&put(b[2])&&put(b[3]);
}
static bool finish(bool ok){bool ended=stop();out(SCL,true);out(SDA,true);return ok&&ended;}
static bool rd(void *ctx,uint32_t reg,uint8_t *v){
    (void)ctx;return finish(map(reg)&&start()&&put((MYY_DAC_ADDR<<1)|1u)&&get(v));
}
static bool wr(void *ctx,uint32_t reg,uint8_t v){(void)ctx;return finish(map(reg)&&put(v));}
static void reset(void *ctx,bool asserted){(void)ctx;out(RST,!asserted);}
static void wait_ms(void *ctx,unsigned ms){(void)ctx;esp_rom_delay_us(ms*1000u);}
static bool hpload_poll(myy_dac_io io,uint8_t want,uint8_t *got){
    uint8_t st=0;
    for(unsigned i=0;i<120u;i++){
        if(!io.read(io.ctx,DAC_INT_STATUS_4,&st))return false;
        if(st&(want|0xd0u)){*got=st;return (st&want)!=0&&!(st&0xd0u);}
        io.delay(io.ctx,5);
    }
    *got=st;return false;
}
static bool hpload_measure_ch(myy_dac_io io,bool right,unsigned *ohms,uint8_t *flags){
    uint8_t st=0,s1=0,s2=0;
    *ohms=0;*flags=0;
    (void)io.read(io.ctx,DAC_INT_STATUS_4,&st);
    bool ok=io.write(io.ctx,DAC_INT_MASK_4,0xff)&&
            io.write(io.ctx,DAC_HP_MEAS_LOAD_1,0x00)&&
            io.write(io.ctx,DAC_HP_MEAS_LOAD_2,0x00)&&
            io.write(io.ctx,DAC_INT_MASK_4,0x00)&&
            io.write(io.ctx,DAC_HP_LOAD_1,0x80)&&
            hpload_poll(io,0x01u,&st);
    if(ok){
        uint8_t ch=right?0x90u:0x80u;
        ok=io.write(io.ctx,DAC_HP_LOAD_1,ch)&&
           io.write(io.ctx,DAC_HP_LOAD_1,(uint8_t)(ch|0x01u))&&
           hpload_poll(io,0x04u,&st);
        if(ok&&io.read(io.ctx,DAC_HP_DC_STAT_1,&s1)&&io.read(io.ctx,DAC_HP_DC_STAT_2,&s2)){
            *ohms=((unsigned)s1>>3)|((unsigned)s2<<5);
        }else ok=false;
    }
    *flags=st;
    (void)io.write(io.ctx,DAC_HP_LOAD_1,0x80);
    (void)io.write(io.ctx,DAC_HP_LOAD_1,0x00);
    (void)hpload_poll(io,0x02u,&st);
    (void)io.write(io.ctx,DAC_INT_MASK_4,0xff);
    (void)io.write(io.ctx,DAC_HP_MEAS_LOAD_1,0x00);
    (void)io.write(io.ctx,DAC_HP_MEAS_LOAD_2,0x00);
    return ok;
}
static unsigned last_hpload_l,last_hpload_r;
static bool hpload_supported;
bool myy_s31_dac_prepare(void){
    out(RST,false);pad(RST,IO_MUX_GPIO53_REG,false);
    out(SCL,true);out(SDA,true);pad(SCL,IO_MUX_GPIO54_REG,true);pad(SDA,IO_MUX_GPIO55_REG,true);
    myy_dac_report r;myy_dac_io io={0,rd,wr,reset,wait_ms};
    ready=myy_dac_init(io,&r);
    selected_rate=ready?48000u:0u;
    esp_rom_printf("MYYK DAC I2C1 ADDR=30 SCL=%u SDA=%u ID=%02x/%02x/%02x READS=%u WRITES=%u\n",
                   (unsigned)in(SCL),(unsigned)in(SDA),r.id[0],r.id[1],r.id[2],r.reads,r.writes);
    if(ready){
        esp_rom_printf("MYYK DAC PREPARED PWR=%02x MCLK=%02x RATE=%02x LEN=%02x ASP=%02x FRAME=%02x\n",r.pwr,r.mclk,r.rate,r.len,r.asp,r.frame);
        esp_rom_printf("MYYK DAC SAFE MUTE=%02x VOL=%02x/%02x FILTER=%02x HP=OFF ASP=OFF I2S=NOT_STARTED\n",r.mute,r.va,r.vb,r.filter);
        /* Enable CS43131 HP_DETECT (0x0D0000) with INV=1 (0xE4, board polarity)
         * and allow 250ms debounce before running HPLOAD DC impedance measurement. */
        uint8_t hpst=0,lstat=0,fl=0,fr=0,det=0xe4u;unsigned zl=0,zr=0;
        (void)io.write(io.ctx,0x0d0000u,0x24u);
        (void)io.write(io.ctx,0x0d0000u,det);
        io.delay(io.ctx,250);myy_rwdt_feed();
        (void)io.read(io.ctx,0x0d0001u,&hpst);
        bool okl=hpload_measure_ch(io,false,&zl,&fl);myy_rwdt_feed();
        bool okr=okl&&hpload_measure_ch(io,true,&zr,&fr);myy_rwdt_feed();
        (void)io.read(io.ctx,0x0e001au,&lstat);
        /* Restore HP_DETECT (0x0D0000) to reset default 0x04 after HPLOAD
         * measurement so unplugged/jack-clamp state never blocks PDN_DONE_INT
         * during myy_tone_close(). */
        (void)io.write(io.ctx,0x0d0000u,0x04u);
        hpload_supported=okl;
        last_hpload_l=okl?zl:0u;last_hpload_r=okr?zr:0u;
        unsigned tier=myy_dac_impedance_tier(last_hpload_l);
        esp_rom_printf("MYYK DAC HPLOAD L=%u R=%u OHM OK=%u/%u DET=%02x FLAGS=%02x/%02x HPST=%02x LSTAT=%02x AUTO_TIER=%u\n",
                       last_hpload_l,last_hpload_r,(unsigned)okl,(unsigned)okr,det,fl,fr,hpst,lstat,tier);
    }else esp_rom_printf("MYYK DAC FAIL STAGE=%u REG=%06x WANT=%02x GOT=%02x MASK=%02x RESET=LOW\n",
                         r.stage,(unsigned)r.reg,r.expected,r.actual,r.mask);
    return ready;
}
void myy_s31_dac_hold_reset(void){out(RST,false);ready=false;selected_rate=0;}
bool myy_s31_dac_is_ready(void){return ready;}
bool myy_s31_dac_select_rate(unsigned hz){
    if(!ready||myy_dac_rate_code(hz)==0xffu)return false;
    myy_dac_report r;myy_dac_io io={0,rd,wr,reset,wait_ms};
    ready=myy_dac_rate_select(io,&r,hz);
    selected_rate=ready?hz:0u;
    if(ready)esp_rom_printf("MYYK DAC RATE=%u CODE=%02x PWR=%02x MUTE=%02x RESULT=PASS\\n",hz,r.rate,r.pwr,r.mute);
    else esp_rom_printf("MYYK DAC RATE=%u RESULT=FAIL REG=%06x WANT=%02x GOT=%02x RESET=LOW\\n",hz,(unsigned)r.reg,r.expected,r.actual);
    myy_rwdt_feed();return ready;
}

/* Bounded analog test only. No DAC writes from the render core. */
extern bool myy_s31_i2s_tone_check(unsigned ms);
static bool tone_clock(void *ctx){(void)ctx;return myy_s31_i2s_tone_check(12);}
static void tone_wait(void *ctx,unsigned ms){
    (void)ctx; if(!myy_s31_i2s_tone_check(ms))esp_rom_delay_us(ms*1000u);myy_rwdt_feed();
}
bool myy_s31_dac_tone_open(unsigned volume){
    if(!ready||selected_rate!=48000u)return false;
    myy_dac_report r;myy_dac_io io={0,rd,wr,reset,tone_wait};
    ready=myy_tone_open(io,&r,volume,tone_clock);
    if(!ready)esp_rom_printf("MYYK TONE DAC OPEN FAIL REG=%06x RESET=LOW\n",(unsigned)r.reg);
    else esp_rom_printf("MYYK ANALOG DAC ON ATTEN=%02x HP=LOW-H ASP=ON\n",myy_tone_volume(volume));
    return ready;
}
bool myy_s31_dac_tone_close(void){
    if(!ready)return false;
    myy_dac_report r;myy_dac_io io={0,rd,wr,reset,tone_wait};
    ready=myy_tone_close(io,&r);
    if(!ready)esp_rom_printf("MYYK TONE DAC CLOSE FAIL REG=%06x RESET=LOW\n",(unsigned)r.reg);
    else esp_rom_printf("MYYK ANALOG DAC OFF PDN_DONE=1 HP=OFF ASP=OFF MUTE=ef\n");
    return ready;
}

#if MYY_WAV_PLAYER
/* Source open/close retain silence-only PCM service points. Live volume
 * uses the separate prefilled-ring clock guard, with DMA IRQs running. */
#include "source_control.h"
extern int esp_rom_printf(const char*,...);
extern bool myy_s31_wav_clock_check(unsigned);
static bool wav_dac_bad;
static unsigned selected_filter,selected_gain;
static bool wav_clock(void *ctx){(void)ctx;if(!myy_s31_wav_clock_check(12))wav_dac_bad=true;return !wav_dac_bad;}
static void wav_wait(void *ctx,unsigned ms){(void)ctx;if(!myy_s31_wav_clock_check(ms))wav_dac_bad=true;myy_rwdt_feed();}
static bool wav_rd(void *ctx,uint32_t reg,uint8_t *v){
    if(wav_dac_bad||!myy_s31_wav_clock_check(0)){wav_dac_bad=true;return false;}
    if(!rd(ctx,reg,v)){wav_dac_bad=true;return false;}return true;
}
static bool wav_wr(void *ctx,uint32_t reg,uint8_t v){
    if(wav_dac_bad||!myy_s31_wav_clock_check(0)){wav_dac_bad=true;return false;}
    if(!wr(ctx,reg,v)){wav_dac_bad=true;return false;}return true;
}
bool myy_s31_dac_wav_open(void){
    if(!ready||!myy_source_analog_allowed(selected_rate,true,true,false,false))return false;
    myy_dac_report r;myy_dac_io io={0,wav_rd,wav_wr,reset,wav_wait};wav_dac_bad=false;
    unsigned tier=selected_gain?selected_gain-1u:myy_dac_impedance_tier(last_hpload_l);
    bool ok=!wav_dac_bad&&
            dac_write_verify(io,&r,DAC_FILTER,myy_dac_filter_reg(selected_filter),0xe7)&&
            myy_tone_open_tier(io,&r,1,wav_clock,tier)&&!wav_dac_bad;
    if(!ok){myy_s31_dac_hold_reset();esp_rom_printf("MYYK SOURCE DAC TRANSACTION FAIL REG=%06x WANT=%02x GOT=%02x CLOCK_BAD=%u RESET=LOW\n",(unsigned)r.reg,r.expected,r.actual,(unsigned)wav_dac_bad);}
    else esp_rom_printf("MYYK DAC GAIN MODE=%s HPLOAD_OHM=%u TIER=%u CLASS_H=%02x HP_OUT=%02x\n",
                        myy_dac_gain_name(selected_gain),last_hpload_l,tier,
                        myy_dac_class_h_for_tier(tier),myy_dac_hp_out_for_tier(tier));
    return ok;
}
bool myy_s31_dac_wav_close(void){
    if(!ready)return false;
    myy_dac_report r;myy_dac_io io={0,wav_rd,wav_wr,reset,wav_wait};wav_dac_bad=false;
    bool ok=myy_tone_close(io,&r)&&!wav_dac_bad;
    if(!ok){myy_s31_dac_hold_reset();esp_rom_printf("MYYK SOURCE DAC TRANSACTION FAIL REG=%06x WANT=%02x GOT=%02x CLOCK_BAD=%u RESET=LOW\n",(unsigned)r.reg,r.expected,r.actual,(unsigned)wav_dac_bad);}
    return ok;
}
extern bool myy_s31_wav_live_clock_ok(void);
static bool live_rd(void *ctx,uint32_t reg,uint8_t *v){
    if(!myy_s31_wav_live_clock_ok()||!rd(ctx,reg,v)||!myy_s31_wav_live_clock_ok()){
        wav_dac_bad=true;return false;
    }return true;
}
static bool live_wr(void *ctx,uint32_t reg,uint8_t v){
    if(!myy_s31_wav_live_clock_ok()||!wr(ctx,reg,v)||!myy_s31_wav_live_clock_ok()){
        wav_dac_bad=true;return false;
    }return true;
}
bool myy_s31_dac_source_volume(unsigned level){
    if(!ready)return false;
    myy_dac_report r;myy_dac_io io={0,live_rd,live_wr,reset,0};wav_dac_bad=false;
    bool ok=myy_source_dac_volume(io,&r,level)&&!wav_dac_bad;
    if(!ok){myy_s31_dac_hold_reset();esp_rom_printf("MYYK SOURCE DAC TRANSACTION FAIL REG=%06x WANT=%02x GOT=%02x CLOCK_BAD=%u RESET=LOW\n",(unsigned)r.reg,r.expected,r.actual,(unsigned)wav_dac_bad);}
    return ok;
}
unsigned myy_s31_dac_filter_now(void){return selected_filter;}
bool myy_s31_dac_set_filter(unsigned mode){
    selected_filter=mode<MYY_DAC_FILTER_COUNT?mode:0u;
    if(!ready)return true;
    myy_dac_report r={0};
    bool live=myy_s31_wav_live_clock_ok();
    myy_dac_io io={0,live?live_rd:rd,live?live_wr:wr,reset,0};
    wav_dac_bad=false;
    bool ok=dac_write_verify(io,&r,DAC_FILTER,myy_dac_filter_reg(selected_filter),0xe7)&&(!live||!wav_dac_bad);
    if(!ok&&live){myy_s31_dac_hold_reset();esp_rom_printf("MYYK SOURCE DAC TRANSACTION FAIL REG=%06x WANT=%02x GOT=%02x CLOCK_BAD=%u RESET=LOW\n",(unsigned)r.reg,r.expected,r.actual,(unsigned)wav_dac_bad);}
    return ok;
}
unsigned myy_s31_dac_gain_now(void){return selected_gain;}
void myy_s31_dac_set_gain(unsigned mode){selected_gain=mode<MYY_DAC_GAIN_COUNT?mode:0u;}
unsigned myy_s31_dac_hpload_ohm(void){return last_hpload_l;}
#endif
