/* Included after GPIO/bitbang helpers in touch_probe.c. No RTOS, heap or ISR.
 * GPIO47/48 are shared by CST820 and AXP2101. Hardware owns pads only during
 * bounded register reads; software retains all register writes and reset. */
#ifndef MYY_INPUT_HW_I2C
#define MYY_INPUT_HW_I2C 1
#endif
#ifndef MYY_TOUCH_I2C_KHZ
#define MYY_TOUCH_I2C_KHZ 400
#endif
#if MYY_TOUCH_I2C_KHZ != 100 && MYY_TOUCH_I2C_KHZ != 400
#error MYY_TOUCH_I2C_KHZ must be 100 or 400
#endif
#include "input_i2c_plan.h"
#if MYY_INPUT_HW_I2C && __has_include("soc/i2c_struct.h") && __has_include("soc/hp_sys_clkrst_reg.h")
#include "soc/i2c_struct.h"
#include "soc/hp_sys_clkrst_reg.h"
#if defined(HP_SYS_CLKRST_I2C0_CTRL0_REG) && defined(DR_REG_I2C0_BASE) && defined(I2C0_SCL_PAD_IN_IDX) && defined(I2C0_SDA_PAD_IN_IDX)
#define MYY_I2C_BACKEND 1
#endif
#endif
#ifndef MYY_I2C_BACKEND
#define MYY_I2C_BACKEND 0
#endif
static struct {unsigned state,mask,ok[2],fail,sw,reason,raw,max_cycles[2],recover_ok,recover_fail;} ih;
#if MYY_I2C_BACKEND
#define IHW (*(volatile i2c_dev_t *)(uintptr_t)DR_REG_I2C0_BASE)
#define ICLOCK HP_SYS_CLKRST_I2C0_CTRL0_REG
static uint32_t saved_clock,saved_in[2];
static bool ih_owned,ih_attached;
#ifndef MYY_I2C_MOCK_CYCLES
static inline uint32_t ih_cycles(void){uint32_t c;__asm__ volatile("rdcycle %0":"=r"(c));return c;}
#else
#define ih_cycles MYY_I2C_MOCK_CYCLES
#endif
static void ih_detach(void){
    if(!ih_attached)return;
    /* Release software latches first, then return the two outputs to GPIO. */
    out(SCL,true);out(SDA,true);
    REG_WRITE(GPIO_FUNC0_OUT_SEL_CFG_REG+4*SCL,SIG_GPIO_OUT_IDX|GPIO_FUNC36_OE_SEL);
    REG_WRITE(GPIO_FUNC0_OUT_SEL_CFG_REG+4*SDA,SIG_GPIO_OUT_IDX|GPIO_FUNC36_OE_SEL);
    REG_WRITE(GPIO_FUNC0_IN_SEL_CFG_REG+4*I2C0_SCL_PAD_IN_IDX,saved_in[0]);
    REG_WRITE(GPIO_FUNC0_IN_SEL_CFG_REG+4*I2C0_SDA_PAD_IN_IDX,saved_in[1]);
    ih_attached=false;
}
static void ih_release(void){
    ih_detach();
    if(ih_owned){IHW.int_ena.val=0;REG_SET_BIT(ICLOCK,HP_SYS_CLKRST_REG_I2C0_RST_EN);REG_WRITE(ICLOCK,saved_clock);ih_owned=false;}
}
static bool ih_open(void){
    saved_clock=REG_READ(ICLOCK);
    /* Refuse to reset an already enabled/claimed controller. */
    if(saved_clock&(HP_SYS_CLKRST_REG_I2C0_APB_CLK_EN|HP_SYS_CLKRST_REG_I2C0_CLK_EN))return false;
    REG_SET_BIT(ICLOCK,HP_SYS_CLKRST_REG_I2C0_APB_CLK_EN);
    REG_SET_BIT(ICLOCK,HP_SYS_CLKRST_REG_I2C0_RST_EN);
    REG_CLR_BIT(ICLOCK,HP_SYS_CLKRST_REG_I2C0_RST_EN);
    REG_CLR_BIT(ICLOCK,HP_SYS_CLKRST_REG_I2C0_CLK_SRC_SEL); /* XTAL */
    REG_SET_FIELD(ICLOCK,HP_SYS_CLKRST_REG_I2C0_CLK_DIV_NUM,0);
    REG_SET_FIELD(ICLOCK,HP_SYS_CLKRST_REG_I2C0_CLK_DIV_NUMERATOR,0);
    REG_SET_FIELD(ICLOCK,HP_SYS_CLKRST_REG_I2C0_CLK_DIV_DENOMINATOR,0);
    REG_SET_BIT(ICLOCK,HP_SYS_CLKRST_REG_I2C0_CLK_EN);
    ih_owned=true;
    IHW.int_ena.val=0;IHW.int_clr.val=0x7ffffu;
    IHW.ctr.val=0;IHW.ctr.ms_mode=1;IHW.ctr.arbitration_en=1;IHW.ctr.clk_en=1;
    IHW.fifo_conf.nonfifo_en=0;
    IHW.filter_cfg.scl_filter_thres=3;IHW.filter_cfg.sda_filter_thres=3;
    IHW.filter_cfg.scl_filter_en=1;IHW.filter_cfg.sda_filter_en=1;
    IHW.ctr.conf_upgate=1;
    return true;
}
static void ih_attach(void){
    saved_in[0]=REG_READ(GPIO_FUNC0_IN_SEL_CFG_REG+4*I2C0_SCL_PAD_IN_IDX);
    saved_in[1]=REG_READ(GPIO_FUNC0_IN_SEL_CFG_REG+4*I2C0_SDA_PAD_IN_IDX);
    /* Pads already open drain, input enabled and pulled up by software init. */
    REG_WRITE(GPIO_FUNC0_IN_SEL_CFG_REG+4*I2C0_SCL_PAD_IN_IDX,GPIO_SIG0_IN_SEL|SCL);
    REG_WRITE(GPIO_FUNC0_IN_SEL_CFG_REG+4*I2C0_SDA_PAD_IN_IDX,GPIO_SIG0_IN_SEL|SDA);
    REG_WRITE(GPIO_FUNC0_OUT_SEL_CFG_REG+4*SCL,I2C0_SCL_PAD_OUT_IDX|GPIO_FUNC36_OE_SEL);
    REG_WRITE(GPIO_FUNC0_OUT_SEL_CFG_REG+4*SDA,I2C0_SDA_PAD_OUT_IDX|GPIO_FUNC36_OE_SEL);
    ih_attached=true;
}
static void ih_timing(unsigned khz){
    /* 40 MHz board XTAL; conservative timings derived from S31 LL.
       At 400 kHz use half-cycle=50; at 100 kHz half-cycle=200. */
    unsigned h=20000u/khz,w=h/2u-2u;
    IHW.scl_low_period.scl_low_period=h+(khz==400u?4u:0u)-1u;
    IHW.scl_high_period.scl_high_period=h-w;
    IHW.scl_high_period.scl_wait_high_period=w;
    IHW.sda_hold.sda_hold_time=h/4u-1;
    IHW.sda_sample.sda_sample_time=h/2u-1;
    IHW.scl_rstart_setup.scl_rstart_setup_time=h-1;
    IHW.scl_stop_setup.scl_stop_setup_time=h-1;
    IHW.scl_start_hold.scl_start_hold_time=h-1;
    IHW.scl_stop_hold.scl_stop_hold_time=h-1;
    IHW.to.time_out_value=16;IHW.to.time_out_en=1;
    IHW.ctr.conf_upgate=1;
}
static bool ih_read(uint8_t addr,uint8_t reg,uint8_t *v,unsigned n){
    myy_i2c_plan p;unsigned client=addr==ADDR?0u:1u;
    if(!ih_owned||!myy_i2c_read_plan(addr,reg,n,&p))return false;
    unsigned result=MYY_I2C_ERR_BUSY;uint32_t raw=0,t=ih_cycles();
    if(in(SCL)&&in(SDA)){
        ih_timing(client?100u:MYY_TOUCH_I2C_KHZ);
        IHW.fifo_conf.tx_fifo_rst=1;IHW.fifo_conf.rx_fifo_rst=1;
        IHW.fifo_conf.tx_fifo_rst=0;IHW.fifo_conf.rx_fifo_rst=0;
        IHW.int_clr.val=0x7ffffu;
        for(unsigned i=0;i<8;i++)IHW.command[i].val=p.cmd[i];
        for(unsigned i=0;i<3;i++)IHW.data.val=p.tx[i];
        IHW.ctr.conf_upgate=1;ih_attach();
        if(!IHW.sr.bus_busy&&in(SCL)&&in(SDA)){
            IHW.ctr.trans_start=1;
            /* 2500 x 1us bounded poll, no interrupt masking, no WFI. */
            result=MYY_I2C_WAIT;
            for(unsigned i=0;i<2500;i++){
                raw=IHW.int_raw.val;
                result=myy_i2c_result(raw,IHW.command[p.stop].command_done,IHW.sr.bus_busy,IHW.sr.rxfifo_cnt,n);
                if(result!=MYY_I2C_WAIT)break;
                esp_rom_delay_us(1);
            }
            if(result==MYY_I2C_WAIT)result=MYY_I2C_ERR_TIMEOUT;
            if(result==MYY_I2C_OK){
                for(unsigned i=0;i<n;i++)v[i]=(uint8_t)IHW.data.fifo_rdata;
                if(!in(SCL)||!in(SDA))result=MYY_I2C_ERR_BUSY;
            }
        }
    }
    if(result!=MYY_I2C_OK){
        ih.reason=result;ih.raw=raw;ih.fail++;ih_release();ih.mask=0;ih.state=2;
        unsigned pulses=0;if(recover_bus(&pulses))ih.recover_ok++;else ih.recover_fail++;
    }else {ih_detach();IHW.int_clr.val=0x7ffffu;ih.ok[client]++;}
    uint32_t d=ih_cycles()-t;if(d>ih.max_cycles[client])ih.max_cycles[client]=d;
    return result==MYY_I2C_OK;
}
#endif
/* Start after original software boot init, qualify only stable read-only IDs.
 * All transactions are serial on Core0. No automatic retry of PMU writes. */
void myy_input_i2c_qualify(bool touch,bool pmu){
#if MYY_I2C_BACKEND
    uint8_t pmu_id=0,t=0,report[7];
    if(!touch||!pmu||!busread_sw(0x34,0x03,&pmu_id,1)||pmu_id==0||pmu_id==0xff||!ih_open()){ih.state=2;ih.reason=8;goto done;}
    for(unsigned i=0;i<8;i++){
        if(!ih_read(ADDR,0xa7,&t,1)||t!=0xb7u){if(ih_owned){ih.reason=9;ih_release();ih.mask=0;ih.state=2;}goto done;}
        if(!ih_read(0x34,0x03,&t,1)||t!=pmu_id){if(ih_owned){ih.reason=9;ih_release();ih.mask=0;ih.state=2;}goto done;}
    }
    if(!ih_read(ADDR,0,report,sizeof(report))){goto done;}
    /* ID transactions alone cannot qualify the multi-byte FIFO path. */
    myy_touch sample;
    if(!myy_touch_decode(report,&sample)){ih.reason=9;ih_release();ih.mask=0;ih.state=2;goto done;}
    ih.mask=3;ih.state=1;
 done:
    esp_rom_printf("MYYK INPUT I2C QUAL STATE=%u MASK=%u PMU_ID=%02x TOUCH_KHZ=%u PMU_KHZ=100 RESULT=%s REASON=%u BACKEND=I2C0_READ_ONLY\n",ih.state,ih.mask,pmu_id,MYY_TOUCH_I2C_KHZ,ih.state==1?"PASS":"FALLBACK",ih.reason);
#else
    (void)touch;(void)pmu;ih.state=2;ih.reason=10;
    esp_rom_printf("MYYK INPUT I2C QUAL STATE=2 MASK=0 RESULT=FALLBACK REASON=10 BACKEND=SOFTWARE\n");
#endif
}
static bool busread(uint8_t addr,uint8_t reg,uint8_t *v,unsigned n){
#if MYY_I2C_BACKEND
    unsigned mask=addr==ADDR?1u:addr==0x34?2u:0u;
    if(ih.state==1&&(ih.mask&mask)){
        /* On failure leave caller to handle retry; do not silently replay read here. */
        return ih_read(addr,reg,v,n);
    }
#endif
    ih.sw++;return busread_sw(addr,reg,v,n);
}
void myy_input_i2c_report(void){
    esp_rom_printf("MYYK INPUT I2C PROFILE STATE=%u MASK=%u TOUCH_OK=%u PMU_OK=%u FAIL=%u SW_READ=%u REASON=%u RAW=%08x TOUCH_MAX_CYCLES=%u PMU_MAX_CYCLES=%u RECOVER_OK=%u RECOVER_FAIL=%u SCOPE=SYNC_READ_ONLY GPIO_IRQ=UNQUALIFIED\n",ih.state,ih.mask,ih.ok[0],ih.ok[1],ih.fail,ih.sw,ih.reason,ih.raw,ih.max_cycles[0],ih.max_cycles[1],ih.recover_ok,ih.recover_fail);
}
