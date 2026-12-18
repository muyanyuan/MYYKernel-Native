/* Exclusive early-boot CST820 probe: GPIO open-drain I2C, no RTOS.
 * Board V4.2: SCL47 SDA48 RST46 INT45, 0x15. Touch reads and serialized PMU key-only access. */
#include <stdint.h>
#include <stdbool.h>
#include "soc/soc.h"
#include "soc/gpio_reg.h"
#include "soc/gpio_sig_map.h"
#include "soc/io_mux_reg.h"
#include "touch_model.h"
#include "touch_recover.h"
#include "watchdog_probe.h"
extern void esp_rom_delay_us(uint32_t);
extern int esp_rom_printf(const char*,...);
#define SCL 47u
#define SDA 48u
#define RST 46u
#define INT 45u
#define ADDR 0x15u
static inline uint32_t bit(unsigned p){return 1u<<(p-32);}
static void out(unsigned p,bool high){REG_WRITE(high?GPIO_OUT1_W1TS_REG:GPIO_OUT1_W1TC_REG,bit(p));}
static bool in(unsigned p){return (REG_READ(GPIO_IN1_REG)&bit(p))!=0;}
static void pad(unsigned p,uint32_t mux,bool output,bool od){
    REG_WRITE(GPIO_ENABLE1_W1TC_REG,bit(p));
    REG_CLR_BIT(mux,MCU_SEL_M|FUN_PU|FUN_PD|SLP_SEL);
    REG_SET_BIT(mux,(PIN_FUNC_GPIO<<MCU_SEL_S)|FUN_IE|(od?FUN_PU:0));
    if(od)REG_SET_BIT(GPIO_PIN0_REG+4*p,GPIO_PIN46_PAD_DRIVER);
    else REG_CLR_BIT(GPIO_PIN0_REG+4*p,GPIO_PIN46_PAD_DRIVER);
    REG_WRITE(GPIO_FUNC0_OUT_SEL_CFG_REG+4*p,SIG_GPIO_OUT_IDX|GPIO_FUNC36_OE_SEL);
    if(output)REG_WRITE(GPIO_ENABLE1_W1TS_REG,bit(p));
}
static void delay(void){esp_rom_delay_us(5);}
static bool clock_high(void){out(SCL,true);for(unsigned i=0;i<100;i++){if(in(SCL)){delay();return true;}delay();}return false;}
static void clock_low(void){out(SCL,false);delay();}
static bool start(void){out(SDA,true);delay();if(!clock_high()||!in(SDA))return false;out(SDA,false);delay();clock_low();return true;}
static bool stop(void){clock_low();out(SDA,false);delay();bool ok=clock_high();out(SDA,true);delay();return ok&&in(SDA);}
static bool put(uint8_t v){
    for(unsigned i=0;i<8;i++){out(SDA,(v&0x80)!=0);delay();if(!clock_high())return false;clock_low();v<<=1;}
    out(SDA,true);delay();if(!clock_high())return false;bool ack=!in(SDA);clock_low();return ack;
}
static bool get(uint8_t *v,bool ack){
    uint8_t b=0;out(SDA,true);delay();
    for(unsigned i=0;i<8;i++){if(!clock_high())return false;b=(uint8_t)((b<<1)|in(SDA));clock_low();}
    out(SDA,!ack);delay();if(!clock_high())return false;clock_low();out(SDA,true);*v=b;return true;
}
static bool busread_sw(uint8_t addr,uint8_t reg,uint8_t *v,unsigned n){
    bool ok=start()&&put(addr<<1)&&put(reg)&&start()&&put((addr<<1)|1u);
    for(unsigned i=0;ok&&i<n;i++)ok=get(v+i,i+1<n);
    bool ended=stop();out(SCL,true);out(SDA,true);return ok&&ended;
}
static void clear_sda(void *c,bool release){(void)c;out(SDA,release);}
static void clear_low(void *c){(void)c;clock_low();}
static bool clear_high(void *c){(void)c;return clock_high();}
static bool clear_read(void *c){(void)c;return in(SDA);}
static void clear_delay(void *c){(void)c;delay();}
static bool recover_bus(unsigned *pulses){
    myy_bus_ops ops={0,clear_sda,clear_low,clear_high,clear_read,clear_delay};
    return myy_bus_clear(ops,pulses);
}
#include "input_i2c_hw.inc"
static void touch_wait(unsigned ms){
    /* Bounded waits; watchdog stays enabled and fed only by Core0. */
    while(ms){unsigned n=ms>50u?50u:ms;esp_rom_delay_us(n*1000u);ms-=n;myy_rwdt_feed();}
}
static bool touch_reset_attempt(unsigned attempt){
    unsigned before=0,after=0;
    out(SCL,true);out(SDA,true);out(RST,false);
    touch_wait(200);
    bool held_clear=recover_bus(&before);
    out(RST,true);touch_wait(200);
    bool released_clear=recover_bus(&after);
    uint8_t id=0;
    bool ack=released_clear&&busread_sw(ADDR,0xa7,&id,1);
    esp_rom_printf("MYYK TOUCH RECOVER try=%u hold_clear=%u release_clear=%u pulses=%u/%u\\n",
        attempt,(unsigned)held_clear,(unsigned)released_clear,before,after);
    esp_rom_printf("MYYK TOUCH CST820 ID=%02x ACK=%u INT=%u SCL=%u SDA=%u\\n",id,(unsigned)ack,(unsigned)in(INT),(unsigned)in(SCL),(unsigned)in(SDA));
    if(ack&&id==0xb7u)return true;
    /* If the touch controller is holding SDA, isolate it in reset so PMU
     * may still be reachable. This cannot guarantee isolation on all boards. */
    out(RST,false);touch_wait(20);
    unsigned isolated=0;bool idle=recover_bus(&isolated);
    esp_rom_printf("MYYK TOUCH OFFLINE reset=LOW bus_idle=%u pulses=%u\\n",(unsigned)idle,isolated);
    return false;
}
bool myy_touch_retry(void){return touch_reset_attempt(1);}
bool myy_touch_init(void){
    out(SCL,true);out(SDA,true);out(RST,false);
    pad(SCL,IO_MUX_GPIO47_REG,true,true);pad(SDA,IO_MUX_GPIO48_REG,true,true);
    pad(INT,IO_MUX_GPIO45_REG,false,false);pad(RST,IO_MUX_GPIO46_REG,true,false);
    for(unsigned i=1;i<=3;i++)if(touch_reset_attempt(i))return true;
    return false;
}
/* The existing decoder consumes registers 0..6 only. Short reads avoid
 * 8 unused bytes of software I2C. Full-length compatibility build available.
 * On a failed short transaction, retry legacy length and latch it until reboot.
 * Do not skip reads based on unqualified touch IRQ polarity/edge behavior. */
#ifndef MYY_TOUCH_FULL_REPORT
#define MYY_TOUCH_FULL_REPORT 0
#endif
static bool touch_full_report=MYY_TOUCH_FULL_REPORT!=0;
bool myy_touch_irq_hint(void){return !in(INT);}
unsigned myy_touch_report_bytes(void){return touch_full_report?15u:7u;}
bool myy_touch_read(myy_touch *t){
    uint8_t b[15];
    if(!touch_full_report){
        unsigned old_state=ih.state;
        if(busread(ADDR,0,b,7)&&myy_touch_decode(b,t))return true;
        /* Hardware transport failure is not evidence that the controller needs 15 bytes. */
        if(old_state==1&&ih.state==2){return busread(ADDR,0,b,7)&&myy_touch_decode(b,t);}
        touch_full_report=true;
        esp_rom_printf("MYYK TOUCH SHORT FALLBACK LEGACY=15\n");
    }
    return busread(ADDR,0,b,sizeof(b))&&myy_touch_decode(b,t);
}

/* Both clients use this bus on Core0, never from the render hart. */
static bool pmu_write(uint8_t reg,uint8_t value){
    bool ok=start()&&put(0x34u<<1)&&put(reg)&&put(value);
    bool ended=stop();out(SCL,true);out(SDA,true);return ok&&ended;
}
static unsigned boot_key_irq;
bool myy_keys_hw_init(void){
    pad(61,IO_MUX_GPIO61_REG,false,false);REG_SET_BIT(IO_MUX_GPIO61_REG,FUN_PU);
    uint8_t en=0,st=0,check=0;
    bool ok=busread(0x34,0x41,&en,1)&&pmu_write(0x41,en|15u)&&busread(0x34,0x41,&check,1)&&(check&15u)==15u&&busread(0x34,0x49,&st,1);
    if(ok&&(st&15u)){boot_key_irq=st&15u;ok=pmu_write(0x49,st&15u); }
    esp_rom_printf("MYYK KEY HW PMU=%u EN=%02x ST=%02x GPIO61=%u\n",(unsigned)ok,check,st,(unsigned)in(61));return ok;
}
bool myy_keys_hw_down(void){return !in(61);}
bool myy_keys_hw_irq(unsigned *irq){
    uint8_t st=0;if(!busread(0x34,0x49,&st,1))return false;
    st&=15u;if(st&&!pmu_write(0x49,st))return false;
    *irq=st|boot_key_irq;boot_key_irq=0;return true;
}

/* Only Core0 may call these, with no flash writers or audio active in this probe.
 * Original V4.2 AXP2101 STATUS1 bit5 VBUS, STATUS2 bits6:5 direction.
 * Refuse power-off on unreadable status or external power. No rail/charge config writes. */
unsigned myy_power_hw_status(void){
    uint8_t st[2];if(!busread_sw(0x34,0x00,st,2))return 0;
    if((st[0]&0x20u)||((st[1]>>5)&3u)==1u)return 2;
    if(!(st[0]&8u))return 0; /* battery not confirmed */
    return 1;
}
bool myy_power_hw_off(void){
    uint8_t v=0;
    if(myy_power_hw_status()!=1||!busread_sw(0x34,0x10,&v,1))return false;
    return pmu_write(0x10,v|1u);
}
