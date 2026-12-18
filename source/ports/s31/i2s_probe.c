#include "esp_attr.h"
/* Early, bounded digital-only I2S1/AHB DMA qualification.
 * The DAC remains muted and its ASP and HP remain powered down.
 * No RTOS, no IDF I2S/GDMA drivers, no AXI DMA changes. */
#include <stdint.h>
#include <stdbool.h>
#include "soc/soc.h"
#include "soc/gpio_reg.h"
#include "soc/gpio_sig_map.h"
#include "soc/io_mux_reg.h"
#include "soc/hp_sys_clkrst_reg.h"
#include "soc/hp_alive_sys_reg.h"
#include "soc/i2s_reg.h"
#include "soc/systimer_reg.h"
#include "soc/ahb_dma_reg.h"
#include "soc/pmu_reg.h"
#include "soc/lp_clkrst_reg.h"
#include "soc/pcnt_reg.h"
#include "modem/i2c_ana_mst_reg.h"
#include "modem/modem_lpcon_reg.h"
#include "soc/regi2c_apll.h"
#include "i2s_model.h"
#include "i2s_rates.h"
#include "i2s_soak.h"
#include "tone_model.h"
#include "watchdog_probe.h"
#include "profile.h"
#include "release_identity.h"
extern int esp_rom_printf(const char*,...);
#define TX I2S_TX_CONF_REG(1)
#define DCONF AHB_DMA_OUT_CONF0_CH0_REG
#define RAW AHB_DMA_OUT_INT_RAW_CH0_REG
#define CLR AHB_DMA_OUT_INT_CLR_CH0_REG
#define FENCE() __asm__ volatile("fence iorw,iorw":::"memory")
typedef struct {uint32_t ctrl,buf,next;} audio_desc;
_Static_assert(sizeof(audio_desc)==12,"AHB descriptor stride");
static _Alignas(64) volatile audio_desc desc[MYY_I2S_N];
static _Alignas(64) uint32_t silence[MYY_I2S_BYTES/4];
static inline uint32_t cyc(void){uint32_t n;__asm__ volatile("csrr %0,mcycle":"=r"(n));return n;}
static bool within(uint32_t start,uint32_t n){return (uint32_t)(cyc()-start)<n;}
/* Counter0 is already configured by native bringup, with its comparator
 * disabled. Core1 is waiting for desktop render_start_flag. No clock writes. */
static bool ref_ready(void){
    uint32_t clk=REG_READ(HP_SYS_CLKRST_SYSTIMER_CTRL0_REG);
    uint32_t conf=REG_READ(SYSTIMER_CONF_REG);
    return !(clk&HP_SYS_CLKRST_REG_SYSTIMER_CLK_SRC_SEL)&&
        (clk&(HP_SYS_CLKRST_REG_SYSTIMER_APB_CLK_EN|HP_SYS_CLKRST_REG_SYSTIMER_CLK_EN))==
        (HP_SYS_CLKRST_REG_SYSTIMER_APB_CLK_EN|HP_SYS_CLKRST_REG_SYSTIMER_CLK_EN)&&
        (conf&(SYSTIMER_CLK_EN|SYSTIMER_TIMER_UNIT0_WORK_EN))==
        (SYSTIMER_CLK_EN|SYSTIMER_TIMER_UNIT0_WORK_EN)&&
        !(conf&(SYSTIMER_TIMER_UNIT0_CORE0_STALL_EN|SYSTIMER_TIMER_UNIT0_CORE1_STALL_EN));
}
static bool ref_now(uint32_t *out){
    REG_WRITE(SYSTIMER_UNIT0_OP_REG,SYSTIMER_TIMER_UNIT0_UPDATE);
    for(unsigned i=0;i<1024u;i++){
        if(REG_READ(SYSTIMER_UNIT0_OP_REG)&SYSTIMER_TIMER_UNIT0_VALUE_VALID){
            *out=REG_READ(SYSTIMER_UNIT0_VALUE_LO_REG);return true;
        }
    }
    return false;
}
static void route(unsigned p,uint32_t mux,unsigned sig){
    REG_WRITE(GPIO_ENABLE1_W1TC_REG,1u<<(p-32));
    REG_CLR_BIT(GPIO_PIN0_REG+4*p,GPIO_PIN46_PAD_DRIVER);
    REG_WRITE(GPIO_FUNC0_OUT_SEL_CFG_REG+4*p,sig|GPIO_FUNC36_OE_SEL);
    REG_CLR_BIT(mux,MCU_SEL_M|FUN_PU|FUN_PD|SLP_SEL|FUN_DRV_M);
    REG_SET_BIT(mux,(PIN_FUNC_GPIO<<MCU_SEL_S)|FUN_IE|(2u<<FUN_DRV_S));
    REG_WRITE(GPIO_ENABLE1_W1TS_REG,1u<<(p-32));
}
static void idle_pin(unsigned p,uint32_t mux){
    REG_WRITE(GPIO_ENABLE1_W1TC_REG,1u<<(p-32));
    REG_WRITE(GPIO_OUT1_W1TC_REG,1u<<(p-32));
    route(p,mux,SIG_GPIO_OUT_IDX);
}
/* Native APLL calibration, exclusively used before desktop starts.
 * Only APLL-specific power strobes; never modify CPU/PSRAM clocks.
 * Every analog transaction and calibration has a hard mcycle bound. */
static bool apll_owned;
static uint32_t apll_old_div,apll_old_sdm,apll_old_gate;
static bool ana_idle(uint32_t reg){
    uint32_t start=cyc();
    while(REG_READ(reg)&REGI2C_RTC_BUSY)if(!within(start,320000u))return false;
    return true;
}
/* Core is qualified at 320 MHz during this boot/runtime probe. No clock
 * modification, only a bounded settling interval. */
static void apll_settle(unsigned us){uint32_t start=cyc();while(within(start,us*320u)){}FENCE();}
static void apll_close(void){
    if(!apll_owned)return;
    REG_CLR_BIT(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_CLK_EN);
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_CLK_SRC_SEL,0);
    REG_SET_BIT(PMU_IMM_HP_CK_POWER_1_REG,PMU_TIE_LOW_GLOBAL_APLL_ICG);
    REG_SET_BIT(PMU_IMM_HP_CK_POWER_1_REG,PMU_TIE_LOW_XPD_APLL|PMU_TIE_LOW_XPD_APLL_I2C);
    REG_CLR_BIT(HP_ALIVE_SYS_HP_CLK_CTRL_REG,HP_ALIVE_SYS_HP_AUDIO_PLL_CLK_EN);
    apll_settle(100u);
    REG_SET_FIELD(LP_AONCLKRST_APLL_DIV_REG,LP_AONCLKRST_APLL_OUT_DIV,apll_old_div);
    REG_SET_FIELD(LP_AONCLKRST_APLL_SDM_REG,LP_AONCLKRST_APLL_SDM,apll_old_sdm);
    if(apll_old_gate)REG_SET_BIT(HP_ALIVE_SYS_HP_CLK_CTRL_REG,HP_ALIVE_SYS_HP_AUDIO_PLL_CLK_EN);
    apll_owned=false;
}
static bool apll_open(myy_apll_plan plan){
    /* This boot probe owns the audio PLL only if neither I2S peripheral
     * is currently consuming it. Other native subsystems use XTAL/CPLL/MPLL. */
    uint32_t tx0=REG_READ(HP_SYS_CLKRST_I2S0_TX_CTRL0_REG),
             rx0=REG_READ(HP_SYS_CLKRST_I2S0_RX_CTRL0_REG),
             tx1=REG_READ(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG),
             rx1=REG_READ(HP_SYS_CLKRST_I2S1_RX_CTRL0_REG);
    if(((tx0&HP_SYS_CLKRST_REG_I2S0_TX_CLK_EN)&&
        ((tx0&HP_SYS_CLKRST_REG_I2S0_TX_CLK_SRC_SEL_M)>>HP_SYS_CLKRST_REG_I2S0_TX_CLK_SRC_SEL_S)==1u)||
       ((rx0&HP_SYS_CLKRST_REG_I2S0_RX_CLK_EN)&&
        ((rx0&HP_SYS_CLKRST_REG_I2S0_RX_CLK_SRC_SEL_M)>>HP_SYS_CLKRST_REG_I2S0_RX_CLK_SRC_SEL_S)==1u)||
       ((tx1&HP_SYS_CLKRST_REG_I2S1_TX_CLK_EN)&&
        ((tx1&HP_SYS_CLKRST_REG_I2S1_TX_CLK_SRC_SEL_M)>>HP_SYS_CLKRST_REG_I2S1_TX_CLK_SRC_SEL_S)==1u)||
       ((rx1&HP_SYS_CLKRST_REG_I2S1_RX_CLK_EN)&&
        ((rx1&HP_SYS_CLKRST_REG_I2S1_RX_CLK_SRC_SEL_M)>>HP_SYS_CLKRST_REG_I2S1_RX_CLK_SRC_SEL_S)==1u)){
        esp_rom_printf("MYYK APLL BUSY\n");return false;
    }
    apll_old_div=REG_GET_FIELD(LP_AONCLKRST_APLL_DIV_REG,LP_AONCLKRST_APLL_OUT_DIV);
    apll_old_sdm=REG_GET_FIELD(LP_AONCLKRST_APLL_SDM_REG,LP_AONCLKRST_APLL_SDM);
    apll_old_gate=REG_READ(HP_ALIVE_SYS_HP_CLK_CTRL_REG)&HP_ALIVE_SYS_HP_AUDIO_PLL_CLK_EN;
    apll_owned=true;
    REG_SET_BIT(PMU_IMM_HP_CK_POWER_1_REG,PMU_TIE_HIGH_XPD_APLL|PMU_TIE_HIGH_XPD_APLL_I2C);
    REG_SET_BIT(PMU_IMM_HP_CK_POWER_1_REG,PMU_TIE_HIGH_GLOBAL_APLL_ICG);
    REG_SET_BIT(HP_ALIVE_SYS_HP_CLK_CTRL_REG,HP_ALIVE_SYS_HP_AUDIO_PLL_CLK_EN);
    apll_settle(100u);
    REG_SET_FIELD(LP_AONCLKRST_APLL_DIV_REG,LP_AONCLKRST_APLL_OUT_DIV,0);
    REG_SET_FIELD(LP_AONCLKRST_APLL_SDM_REG,LP_AONCLKRST_APLL_SDM,plan.sdm);
    FENCE();
    apll_settle(10u);
    uint32_t cal_before=REG_READ(HP_SYS_CLKRST_ANA_PLL_CTRL0_REG);
    uint32_t old_clk=REG_READ(MODEM_LPCON_CLK_CONF_REG)&MODEM_LPCON_CLK_I2C_MST_EN;
    REG_SET_BIT(MODEM_LPCON_CLK_CONF_REG,MODEM_LPCON_CLK_I2C_MST_EN);
    uint32_t old_sel=REG_READ(I2C_ANA_MST_ANA_CONF1_REG);
    unsigned sel=(REG_READ(I2C_ANA_MST_ANA_CONF2_REG)&(REGI2C_APLL_BIT_MASK<<REGI2C_CONF2_SLAVE_SEL_V))?0u:1u;
    uint32_t reg=I2C_ANA_MST_I2C_CTRL_REG(sel);
    bool ok=ana_idle(I2C_ANA_MST_I2C_CTRL_REG(0))&&ana_idle(I2C_ANA_MST_I2C_CTRL_REG(1));
    if(ok){
        REG_WRITE(I2C_ANA_MST_ANA_CONF1_REG,~(REGI2C_APLL_BIT_MASK<<REGI2C_CONF1_SLAVE_SEL_V)&I2C_ANA_MST_ANA_CONF1_M);
        const unsigned cal[]={0x0f,0x3f,0x1f};
        for(unsigned i=0;i<3&&ok;i++){
            REG_WRITE(reg,(I2C_APLL<<REGI2C_RTC_SLAVE_ID_S)|(I2C_APLL_IR_CAL_DELAY<<REGI2C_RTC_ADDR_S)|
                (1u<<REGI2C_RTC_WR_CNTL_S)|(cal[i]<<REGI2C_RTC_DATA_S));
            ok=ana_idle(reg);
            if(ok)apll_settle(2u);
        }
        uint32_t start=cyc();
        while(ok&&!(REG_READ(HP_SYS_CLKRST_ANA_PLL_CTRL0_REG)&HP_SYS_CLKRST_REG_PLLA_CAL_END)){
            if(!within(start,6400000u))ok=false;
            else apll_settle(1u);
        }
        REG_WRITE(I2C_ANA_MST_ANA_CONF1_REG,old_sel);
    }
    if(!old_clk)REG_CLR_BIT(MODEM_LPCON_CLK_CONF_REG,MODEM_LPCON_CLK_I2C_MST_EN);
    if(ok)apll_settle(100u);
    ok=ok&&REG_GET_FIELD(LP_AONCLKRST_APLL_DIV_REG,LP_AONCLKRST_APLL_OUT_DIV)==0u&&
        REG_GET_FIELD(LP_AONCLKRST_APLL_SDM_REG,LP_AONCLKRST_APLL_SDM)==plan.sdm;
    esp_rom_printf("MYYK APLL RATE=%u TARGET=%u SDM=%06x CAL=%u STATUS=%08x\n",plan.rate.hz,plan.pll_hz,plan.sdm,
        (unsigned)ok,REG_READ(HP_SYS_CLKRST_ANA_PLL_CTRL0_REG));
    esp_rom_printf("MYYK APLL DETAIL DIV_REG=%08x SDM_REG=%08x CAL_BEFORE=%08x CAL_AFTER=%08x GATE=%08x\n",
        REG_READ(LP_AONCLKRST_APLL_DIV_REG),REG_READ(LP_AONCLKRST_APLL_SDM_REG),cal_before,
        REG_READ(HP_SYS_CLKRST_ANA_PLL_CTRL0_REG),REG_READ(HP_ALIVE_SYS_HP_CLK_CTRL_REG));
    if(!ok)apll_close();
    return ok;
}
/* GPIO51 is both the I2S output and input-enabled pad. PCNT0 unit0
 * counts rising LR edges independently from the DMA polling loop.
 * 60ms window: 384kHz -> 23040 edges, below signed 16-bit limit. */
static uint32_t pcnt_saved_mux;
static bool pcnt_owned;
#define PCNT_MUX (GPIO_FUNC0_IN_SEL_CFG_REG+4u*PCNT0_SIG_CH0_IN0_IDX)
static bool pcnt_open(void){
    if(REG_READ(HP_SYS_CLKRST_PCNT_CTRL0_REG)&HP_SYS_CLKRST_REG_PCNT0_APB_CLK_EN)return false;
    pcnt_owned=true;pcnt_saved_mux=REG_READ(PCNT_MUX);
    REG_SET_BIT(HP_SYS_CLKRST_PCNT_CTRL0_REG,HP_SYS_CLKRST_REG_PCNT0_APB_CLK_EN);
    REG_SET_BIT(HP_SYS_CLKRST_PCNT_CTRL0_REG,HP_SYS_CLKRST_REG_PCNT0_RST_EN);
    REG_CLR_BIT(HP_SYS_CLKRST_PCNT_CTRL0_REG,HP_SYS_CLKRST_REG_PCNT0_RST_EN);
    REG_WRITE(PCNT_CTRL_REG(0),PCNT_CLK_EN|PCNT_CNT_PAUSE_U0|PCNT_PULSE_CNT_RST_U0);
    REG_WRITE(PCNT_U0_CONF0_REG(0),1u<<PCNT_CH0_POS_MODE_U0_S);
    REG_WRITE(PCNT_U0_CONF2_REG(0),0x80007fffu);
    REG_WRITE(PCNT_INT_ENA_REG(0),0);REG_WRITE(PCNT_INT_CLR_REG(0),15);
    REG_WRITE(PCNT_MUX,GPIO_SIG0_IN_SEL|51u);
    REG_WRITE(PCNT_CTRL_REG(0),PCNT_CLK_EN|PCNT_CNT_PAUSE_U0);
    return true;
}
static void pcnt_close(void){
    if(!pcnt_owned)return;
    REG_SET_BIT(PCNT_CTRL_REG(0),PCNT_CNT_PAUSE_U0);
    REG_WRITE(PCNT_MUX,pcnt_saved_mux);
    REG_SET_BIT(HP_SYS_CLKRST_PCNT_CTRL0_REG,HP_SYS_CLKRST_REG_PCNT0_RST_EN);
    REG_CLR_BIT(HP_SYS_CLKRST_PCNT_CTRL0_REG,HP_SYS_CLKRST_REG_PCNT0_RST_EN);
    REG_CLR_BIT(HP_SYS_CLKRST_PCNT_CTRL0_REG,HP_SYS_CLKRST_REG_PCNT0_APB_CLK_EN);
    pcnt_owned=false;
}
/* SDK S31 i2s_ll_tx_set_raw_clk_div explicitly requires this field order
 * to avoid the double-division issue. Do NOT combine these writes. */
static void i2s_program_divider(myy_rate_plan plan,myy_rate_div d,bool high){
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_N,2);
    REG_CLR_BIT(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_YN1);
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_Y,1);
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_Z,0);
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_X,0);
    FENCE();
    /* Let the temporary small divider propagate across clock domains. */
    if(high)apll_settle(10u);
    if(d.yn1)REG_SET_BIT(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_YN1);
    else REG_CLR_BIT(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_YN1);
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_Z,d.z);
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_Y,d.y);
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_X,d.x);
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_N,plan.n);
    FENCE();
    if(high)apll_settle(10u);
}
static bool config(myy_rate_plan plan,bool high){
    myy_rate_div d=myy_rate_encode(plan);
    REG_SET_BIT(HP_SYS_CLKRST_I2S1_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_APB_CLK_EN);
    REG_SET_BIT(HP_ALIVE_SYS_HP_PAD_I2S1_CTRL_REG,HP_ALIVE_SYS_HP_PAD_I2S1_MCLK_EN);
    REG_SET_BIT(HP_SYS_CLKRST_I2S1_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_APB_RST_EN);
    REG_CLR_BIT(HP_SYS_CLKRST_I2S1_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_APB_RST_EN);
    REG_SET_BIT(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_CLK_EN);
    REG_SET_BIT(HP_SYS_CLKRST_I2S1_RX_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_MST_CLK_SEL);
    REG_SET_FIELD(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_CLK_SRC_SEL,high?1u:0u);
    i2s_program_divider(plan,d,high);
    if(REG_GET_FIELD(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_N)!=plan.n||
       REG_GET_FIELD(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_Z)!=d.z||
       REG_GET_FIELD(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_Y)!=d.y||
       REG_GET_FIELD(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_DIV_X)!=d.x||
       !!(REG_READ(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG)&HP_SYS_CLKRST_REG_I2S1_TX_DIV_YN1)!=!!d.yn1){
        esp_rom_printf("MYYK I2S DIV READBACK FAIL RATE=%u\n",plan.hz);return false;
    }
    REG_SET_BIT(TX,I2S_TX_RESET|I2S_TX_FIFO_RESET);
    REG_CLR_BIT(TX,I2S_TX_RESET|I2S_TX_FIFO_RESET);
    REG_WRITE(TX,I2S_TX_STOP_EN|I2S_TX_PCM_BYPASS|I2S_TX_MSB_SHIFT|I2S_TX_BCK_NO_DLY|
        I2S_TX_LEFT_ALIGN|I2S_TX_TDM_EN|I2S_TX_MONO_FST_VLD|(1u<<I2S_TX_BCK_DIV_NUM_S));
    REG_WRITE(I2S_TX_CONF1_REG(1),(31u<<I2S_TX_TDM_WS_WIDTH_S)|(31u<<I2S_TX_BITS_MOD_S)|
        (31u<<I2S_TX_HALF_SAMPLE_BITS_S)|(31u<<I2S_TX_TDM_CHAN_BITS_S));
    REG_WRITE(I2S_TX_TDM_CTRL_REG(1),I2S_TX_TDM_CHAN0_EN|I2S_TX_TDM_CHAN1_EN|(1u<<I2S_TX_TDM_TOT_CHAN_NUM_S));
    REG_WRITE(I2S_INT_ENA_REG(1),0);
    REG_WRITE(I2S_INT_CLR_REG(1),0xffffffffu);
    REG_SET_BIT(TX,I2S_TX_UPDATE);
    uint32_t t=cyc();
    while(REG_READ(TX)&I2S_TX_UPDATE)if(!within(t,3000000u))return false;
    return true;
}
static unsigned tone_channel;
static void dma_config(bool tone,bool pattern){
    REG_SET_BIT(HP_SYS_CLKRST_AHB_PDMA_CTRL0_REG,HP_SYS_CLKRST_REG_AHB_PDMA_SYS_CLK_EN);
    REG_SET_BIT(AHB_DMA_MISC_CONF_REG,AHB_DMA_CLK_EN);
    /* Reset only the reserved TX channel, not the whole controller. */
    REG_SET_BIT(DCONF,AHB_DMA_OUT_RST_CH0);
    REG_CLR_BIT(DCONF,AHB_DMA_OUT_RST_CH0);
    REG_WRITE(AHB_DMA_OUT_INT_ENA_CH0_REG,0);
    REG_WRITE(CLR,0x7f);
    REG_WRITE(DCONF,AHB_DMA_OUT_EOF_MODE_CH0|AHB_DMA_OUTDSCR_BURST_EN_CH0);
    /* Static, immutable silence ring: no writeback, no software refills. */
    REG_CLR_BIT(AHB_DMA_OUT_CONF1_CH0_REG,AHB_DMA_OUT_CHECK_OWNER_CH0);
    REG_WRITE(AHB_DMA_OUT_PERI_SEL_CH0_REG,5); /* SDK I2S1CH0, AHB */
    for(unsigned i=0;i<MYY_I2S_BYTES/4;i++)silence[i]=tone?myy_tone_word(i,tone_channel):pattern?myy_pcm_pattern(i):0;
    for(unsigned i=0;i<MYY_I2S_N;i++){
        desc[i]=(audio_desc){tone?MYY_TONE_CTRL:MYY_I2S_CTRL,(uint32_t)(uintptr_t)silence,(uint32_t)(uintptr_t)&desc[(i+1)%MYY_I2S_N]};
    }
    FENCE();
    REG_WRITE(AHB_DMA_OUT_LINK_ADDR_CH0_REG,(uint32_t)(uintptr_t)desc);
}
static void stop(bool dma){
    REG_CLR_BIT(TX,I2S_TX_START);
    if(dma){
        REG_SET_BIT(AHB_DMA_OUT_LINK_CH0_REG,AHB_DMA_OUTLINK_STOP_CH0);
        REG_SET_BIT(DCONF,AHB_DMA_OUT_RST_CH0);
        REG_CLR_BIT(DCONF,AHB_DMA_OUT_RST_CH0);
        REG_WRITE(CLR,0x7f);
    }
    REG_SET_BIT(HP_SYS_CLKRST_I2S1_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_APB_RST_EN);
    REG_CLR_BIT(HP_SYS_CLKRST_I2S1_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_APB_RST_EN);
    REG_CLR_BIT(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG,HP_SYS_CLKRST_REG_I2S1_TX_CLK_EN);
    idle_pin(50,IO_MUX_GPIO50_REG);idle_pin(51,IO_MUX_GPIO51_REG);idle_pin(52,IO_MUX_GPIO52_REG);
}
static bool rate_probe_payload(myy_rate_plan plan,bool pattern,bool high,bool count_hw,const uint32_t *fixture){
    unsigned eof=0,seqerr=0,lr=0,raw=0,prev=0,first=0,last=0,lrfirst=0,lrlast=0;
    uint32_t refstart=0,refend=0,stamp=0,polls=0;
    bool timer_ok=ref_ready()&&ref_now(&stamp);
    if(!timer_ok){esp_rom_printf("MYYK I2S REF FAIL NOT_READY\n");return false;}
    if(!config(plan,high)){stop(false);esp_rom_printf("MYYK I2S FAIL UPDATE\n");return false;}
    dma_config(false,pattern);
    if(fixture){for(unsigned i=0;i<MYY_I2S_BYTES/4;i++)silence[i]=fixture[i%128u];FENCE();}
    route(50,IO_MUX_GPIO50_REG,I2S1_O_SD_PAD_OUT_IDX);
    route(51,IO_MUX_GPIO51_REG,I2S1_O_WS_PAD_OUT_IDX);
    route(52,IO_MUX_GPIO52_REG,I2S1_O_BCK_PAD_OUT_IDX);
    esp_rom_printf("MYYK I2S CONFIG SRC=%s RATE=%u BCLK=%u N=%u FRAC=%u/%u DMA=AHB0 TRIG=5\n",high?"APLL":"XTAL",plan.hz,plan.hz*64u,plan.n,plan.b,plan.a);
    esp_rom_printf("MYYK I2S REG CLK=%08x DIV=%08x TX=%08x CPU_STATUS=%08x\n",
        REG_READ(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG),REG_READ(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG),
        REG_READ(TX),REG_READ(HP_SYS_CLKRST_CPU_CLK_STATUS0_REG));
    if(count_hw&&!pcnt_open()){stop(true);esp_rom_printf("MYYK PCNT BUSY\n");return false;}
    REG_SET_BIT(AHB_DMA_OUT_LINK_CH0_REG,AHB_DMA_OUTLINK_START_CH0);
    REG_SET_BIT(TX,I2S_TX_START);
    uint32_t t=cyc();
    if(count_hw)REG_CLR_BIT(PCNT_CTRL_REG(0),PCNT_CNT_PAUSE_U0);
    timer_ok=ref_now(&refstart);refend=refstart;
    bool ws=(REG_READ(GPIO_IN1_REG)&(1u<<(51-32)))!=0;
    /* Independent time window, hard mcycle escape even if timer freezes.
     * Low-word unsigned subtraction is safe for this short probe. */
    while(timer_ok&&within(t,64000000u)){
        bool n=(REG_READ(GPIO_IN1_REG)&(1u<<(51-32)))!=0;
        if(!count_hw&&n&&!ws){
            if(!(timer_ok=ref_now(&stamp)))break;
            if(!lr)lrfirst=stamp;
            lrlast=stamp;lr++;
        }
        ws=n;
        raw=REG_READ(RAW);
        if(raw&MYY_I2S_ERR_MASK)break;
        if(raw&AHB_DMA_OUT_EOF_CH0_INT_RAW){
            uint32_t addr=REG_READ(AHB_DMA_OUT_EOF_DES_ADDR_CH0_REG);
            if(!(timer_ok=ref_now(&stamp)))break;
            REG_WRITE(CLR,AHB_DMA_OUT_EOF_CH0_INT_CLR|AHB_DMA_OUT_DONE_CH0_INT_CLR);
            unsigned idx=MYY_I2S_N;
            for(unsigned i=0;i<MYY_I2S_N;i++)if(addr==(uint32_t)(uintptr_t)&desc[i])idx=i;
            if(idx>=MYY_I2S_N||(!eof?idx!=0:idx!=(prev+1)%MYY_I2S_N))seqerr++;
            prev=idx;if(!eof)first=stamp;last=stamp;eof++;
        }
        if((++polls&31u)==0u){
            if(!(timer_ok=ref_now(&refend)))break;
            if((uint32_t)(refend-refstart)>=(count_hw?MYY_HIGH_WINDOW_TICKS:MYY_I2S_WINDOW_TICKS))break;
        }
    }
    if(count_hw){
        REG_SET_BIT(PCNT_CTRL_REG(0),PCNT_CNT_PAUSE_U0);
        timer_ok=timer_ok&&ref_now(&refend);
        lr=REG_GET_FIELD(PCNT_U0_CNT_REG(0),PCNT_PULSE_CNT_U0);
    }
    unsigned elapsed=cyc()-t;
    uint32_t final_clk=REG_READ(HP_SYS_CLKRST_I2S1_TX_CTRL0_REG),final_div=REG_READ(HP_SYS_CLKRST_I2S1_TX_DIV_CTRL0_REG),final_tx=REG_READ(TX);
    if(count_hw)pcnt_close();
    uint32_t ticks=refend-refstart;
    uint32_t link=REG_READ(AHB_DMA_OUT_LINK_CH0_REG);
    uint32_t final_raw=REG_READ(RAW);
    bool hung=(REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW)!=0;
    stop(true);
    unsigned dma_hz=myy_i2s_rate(eof,MYY_I2S_FRAMES,last-first);
    unsigned lr_hz=count_hw?myy_count_rate(lr,ticks):myy_i2s_rate(lr,1,lrlast-lrfirst);
    uint32_t target_ticks=count_hw?MYY_HIGH_WINDOW_TICKS:MYY_I2S_WINDOW_TICKS;
    bool ref_ok=timer_ok&&ref_ready()&&ticks>=target_ticks&&ticks<=target_ticks+16000u;
    unsigned bad=0;
    for(unsigned i=0;i<MYY_I2S_BYTES/4;i++)
        if(((volatile uint32_t *)silence)[i]!=(fixture?fixture[i%128u]:pattern?myy_pcm_pattern(i):0u))bad++;
    bool ok=ref_ok&&!hung&&eof>=10&&seqerr==0&&!bad&&!((raw|final_raw)&MYY_I2S_ERR_MASK)&&
        myy_rate_match(dma_hz,plan.hz,20)&&myy_rate_match(lr_hz,plan.hz,2)&&(!count_hw||lr<32767u);
    esp_rom_printf("MYYK I2S REF XTAL=40000000 TIMER_HZ=16000000 TICKS=%u CPU_HZ=%u VALID=%u\n",
        ticks,myy_i2s_cpu_hz(elapsed,ticks),ref_ok?1u:0u);
    esp_rom_printf("MYYK I2S DMA EOF=%u SEQERR=%u RAW=%08x LINK=%08x CYCLES=%u HUNG=%u\n",eof,seqerr,raw|final_raw,link,elapsed,(unsigned)hung);
    esp_rom_printf("MYYK I2S PACE DMA_HZ=%u LR_HZ=%u LR_EDGES=%u RESULT=%s STOPPED=1 HP=OFF ASP=OFF\n",dma_hz,lr_hz,lr,ok?"PASS":"FAIL");
    if(high)esp_rom_printf("MYYK I2S HIGH DETAIL RATE=%u HALF_RATE=%u CLK_END=%08x DIV_END=%08x TX_END=%08x PLL_DIV=%08x\n",
        plan.hz,(unsigned)(myy_rate_match(dma_hz,plan.hz/2u,20u)&&myy_rate_match(lr_hz,plan.hz/2u,2u)),final_clk,final_div,final_tx,REG_READ(LP_AONCLKRST_APLL_DIV_REG));
    esp_rom_printf("MYYK I2S RATE=%u PCM_PATTERN=%u SRAM_ERR=%u RESULT=%s LR_METHOD=%s\n",
        plan.hz,(unsigned)pattern,bad,ok?"PASS":"FAIL",count_hw?"PCNT":"GPIO");
    return ok;
}
static bool rate_probe(myy_rate_plan plan,bool pattern,bool high,bool count_hw){return rate_probe_payload(plan,pattern,high,count_hw,0);}
extern bool myy_s31_dac_select_rate(unsigned);
extern void myy_s31_dac_hold_reset(void);
/* All callers have stopped I2S. DAC rate changes are allowed only with
 * TX clock disabled (except power-on default: TX must not be running).
 * ASP and HP are separately checked by dac_rate_select. */
static bool i2s_tx_stopped(void){
    return !(REG_READ(HP_SYS_CLKRST_I2S1_CTRL0_REG)&HP_SYS_CLKRST_REG_I2S1_APB_CLK_EN)||!(REG_READ(TX)&I2S_TX_START);
}
static bool select_stopped(unsigned hz){
    if(!i2s_tx_stopped()){
        myy_s31_dac_hold_reset();return false;
    }
    return myy_s31_dac_select_rate(hz);
}
/* One uninterrupted second of the qualified static PCM test ring.
 * Not a refill/decoder service: this checks sustained EOF order and pace.
 * Clock edge rate is independently checked by the preceding PCNT probe. */
static bool dma_soak(myy_rate_plan plan,bool high){
    uint32_t begin=0,now=0,stamp=0,first=0,last=0,raw=0,final_raw=0;
    unsigned eof=0,prev=0,seqerr=0,polls=0,feed_at=0,bad=0;
    bool timer_ok=ref_ready()&&ref_now(&stamp);
    if(!timer_ok||!config(plan,high)){stop(false);return false;}
    dma_config(false,true);
    route(50,IO_MUX_GPIO50_REG,I2S1_O_SD_PAD_OUT_IDX);
    route(51,IO_MUX_GPIO51_REG,I2S1_O_WS_PAD_OUT_IDX);
    route(52,IO_MUX_GPIO52_REG,I2S1_O_BCK_PAD_OUT_IDX);
    REG_SET_BIT(AHB_DMA_OUT_LINK_CH0_REG,AHB_DMA_OUTLINK_START_CH0);
    REG_SET_BIT(TX,I2S_TX_START);
    uint32_t t=cyc();
    timer_ok=ref_now(&begin);now=begin;
    while(timer_ok&&within(t,384000000u)){
        raw=REG_READ(RAW);
        if((raw&MYY_I2S_ERR_MASK)||(REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW))break;
        if(raw&AHB_DMA_OUT_EOF_CH0_INT_RAW){
            uint32_t addr=REG_READ(AHB_DMA_OUT_EOF_DES_ADDR_CH0_REG);
            if(!(timer_ok=ref_now(&stamp)))break;
            REG_WRITE(CLR,AHB_DMA_OUT_EOF_CH0_INT_CLR|AHB_DMA_OUT_DONE_CH0_INT_CLR);
            unsigned idx=MYY_I2S_N;
            for(unsigned i=0;i<MYY_I2S_N;i++)if(addr==(uint32_t)(uintptr_t)&desc[i])idx=i;
            if(idx>=MYY_I2S_N||(!eof?idx!=0:idx!=(prev+1)%MYY_I2S_N)){seqerr++;break;}
            prev=idx;if(!eof)first=stamp;last=stamp;eof++;
            if(eof-feed_at>=32u){myy_rwdt_feed();feed_at=eof;}
        }
        if((++polls&31u)==0u){
            if(!(timer_ok=ref_now(&now)))break;
            if((uint32_t)(now-begin)>=MYY_I2S_REF_HZ)break;
        }
    }
    final_raw=REG_READ(RAW);
    bool hung=(REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW)!=0;
    stop(true);
    for(unsigned i=0;i<MYY_I2S_BYTES/4;i++)
        if(((volatile uint32_t *)silence)[i]!=myy_pcm_pattern(i))bad++;
    unsigned hz=myy_i2s_rate(eof,MYY_I2S_FRAMES,last-first);
    uint32_t ticks=now-begin;
    /* Expected EOF count allows one incomplete descriptor at each boundary. */
    bool ok=myy_soak_valid(plan.hz,hz,eof,ticks,timer_ok&&ref_ready(),seqerr,bad,hung,raw|final_raw);
    esp_rom_printf("MYYK I2S SOAK RATE=%u TICKS=%u EOF=%u DMA_HZ=%u SEQERR=%u RAW=%08x SRAM_ERR=%u HUNG=%u RESULT=%s\\n",
        plan.hz,ticks,eof,hz,seqerr,raw|final_raw,bad,(unsigned)hung,ok?"PASS":"FAIL");
    myy_rwdt_feed();return ok;
}
#if MYY_NORMAL_PLAYER
static unsigned normal_low_pass,normal_high_pass;
bool myy_s31_normal_rate_ok(unsigned rate){
    for(unsigned i=0;i<MYY_RATE_COUNT;i++)if(myy_rates[i].hz==rate)return (normal_low_pass&(1u<<i))!=0;
    for(unsigned i=0;i<MYY_HIGH_COUNT;i++)if(myy_high_rates[i].rate.hz==rate)return (normal_high_pass&(1u<<i))!=0;
    return false;
}
#endif
#if MYY_NORMAL_PLAYER && MYY_SD_AUDIO_OVERLAP && MYY_SD_RESIDENT
/* Boot-only multirate muted static ring, while SD owns a real read-only async
 * transaction. No source/DMA ISR ownership, no DAC power changes. */
static unsigned overlap_eof,overlap_prev,overlap_seqerr;
static uint32_t overlap_first,overlap_last,overlap_raw,overlap_poll_last,overlap_poll_max,overlap_poll_limit;
static bool overlap_poll_seen;
static bool overlap_checkpoint(void){
    uint32_t stamp_now=0;
    if(!ref_now(&stamp_now)){overlap_raw|=0x40000000u;return false;}
    if(overlap_poll_seen){uint32_t gap=stamp_now-overlap_poll_last;
        if(gap>overlap_poll_max)overlap_poll_max=gap;
        if(gap>=overlap_poll_limit)overlap_raw|=0x20000000u;}
    overlap_poll_seen=true;overlap_poll_last=stamp_now;
    uint32_t raw=REG_READ(RAW);overlap_raw|=raw&MYY_I2S_ERR_MASK;
    if(REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW)overlap_raw|=0x80000000u;
    if(raw&AHB_DMA_OUT_EOF_CH0_INT_RAW){
        uint32_t addr=REG_READ(AHB_DMA_OUT_EOF_DES_ADDR_CH0_REG),stamp=stamp_now;
        REG_WRITE(CLR,AHB_DMA_OUT_EOF_CH0_INT_CLR|AHB_DMA_OUT_DONE_CH0_INT_CLR);
        unsigned idx=MYY_I2S_N;
        for(unsigned i=0;i<MYY_I2S_N;i++)if(addr==(uint32_t)(uintptr_t)&desc[i])idx=i;
        if(idx>=MYY_I2S_N||(!overlap_eof?idx!=0:idx!=(overlap_prev+1u)%MYY_I2S_N))overlap_seqerr++;
        overlap_prev=idx;if(!overlap_eof)overlap_first=stamp;overlap_last=stamp;overlap_eof++;
    }
    return !overlap_raw&&!overlap_seqerr;
}
static bool overlap_qualify(unsigned rate,bool (*read_test)(bool (*)(void)),bool flac_work){
    if(!read_test||!myy_s31_normal_rate_ok(rate)||!i2s_tx_stopped()||!ref_ready())return false;
    myy_rate_plan plan=myy_rates[0];bool high=rate!=48000u;
    unsigned hi=0;
    if(high){
        for(;hi<MYY_HIGH_COUNT;hi++)if(myy_high_rates[hi].rate.hz==rate)break;
        if(hi==MYY_HIGH_COUNT)return false;
        plan=myy_high_rates[hi].rate;
    }
    if(!select_stopped(rate))goto restore_fail;
    if(high&&!apll_open(myy_high_rates[hi]))goto restore_fail;
    if(!config(plan,high)){stop(false);apll_close();goto restore_fail;}
    dma_config(false,false);
    route(50,IO_MUX_GPIO50_REG,I2S1_O_SD_PAD_OUT_IDX);
    route(51,IO_MUX_GPIO51_REG,I2S1_O_WS_PAD_OUT_IDX);
    route(52,IO_MUX_GPIO52_REG,I2S1_O_BCK_PAD_OUT_IDX);
    overlap_eof=overlap_prev=overlap_seqerr=0;overlap_first=overlap_last=overlap_raw=0;
    overlap_poll_seen=false;overlap_poll_max=0;overlap_poll_limit=rate==384000u?10240u:rate==192000u?20480u:81920u;
    REG_SET_BIT(AHB_DMA_OUT_LINK_CH0_REG,AHB_DMA_OUTLINK_START_CH0);
    REG_SET_BIT(TX,I2S_TX_START);
    bool sd_ok=overlap_checkpoint()&&read_test(overlap_checkpoint);
    sd_ok=overlap_checkpoint()&&sd_ok;
    stop(true);
    unsigned bad=0;for(unsigned i=0;i<MYY_I2S_BYTES/4;i++)if(((volatile uint32_t *)silence)[i])bad++;
    unsigned hz=myy_i2s_rate(overlap_eof,MYY_I2S_FRAMES,overlap_last-overlap_first);
    if(high)apll_close();
    bool restored=select_stopped(48000u);
    if(!restored){myy_s31_dac_hold_reset();normal_low_pass=normal_high_pass=0;}
    /* A short observation is biased by the first/last polling latency.
     * At 384 kHz, 512 EOFs span ~341 ms; 640 us endpoint uncertainty
     * is below the existing 0.2% rate tolerance. No tolerance change. */
    bool ok=restored&&sd_ok&&overlap_eof>=(flac_work||rate==384000u?512u:rate==192000u?256u:64u)&&!overlap_seqerr&&!overlap_raw&&!bad&&myy_rate_match(hz,rate,2u);
    esp_rom_printf("MYYK %s I2S OVERLAP RESULT=%s RATE=%u EOF=%u DMA_HZ=%u SEQERR=%u RAW=%08x SRAM_ERR=%u %s=%u STOPPED=1 RESTORE_48=%u SCOPE=%s\n",flac_work?"FLAC32":"SD",ok?"PASS":"FAIL",rate,overlap_eof,hz,overlap_seqerr,overlap_raw,bad,flac_work?"WORK":"SD",(unsigned)sd_ok,(unsigned)restored,flac_work?"BOOT_MEMORY_FLAC_STATIC_SILENCE":"BOOT_STATIC_SILENCE_NOT_FLAC");
    esp_rom_printf("MYYK I2S OVERLAP POLL RATE=%u MAX_US=%u LIMIT_US=%u RESULT=%s\n",rate,overlap_poll_max/16u,overlap_poll_limit/16u,(overlap_raw&0x60000000u)?"FAIL":"PASS");
    return ok;
restore_fail:
    if(!select_stopped(48000u)){myy_s31_dac_hold_reset();normal_low_pass=normal_high_pass=0;}
    return false;
}
bool myy_s31_i2s_sd_overlap_qualify(unsigned rate,bool (*read_test)(bool (*)(void))){return overlap_qualify(rate,read_test,false);}
#endif
/* Only boot qualification retries, with TX stopped and DAC outputs off.
 * Never compensate a failed measurement by changing requested frequency. */
static bool high_rate_qualify(myy_apll_plan plan){
    for(unsigned attempt=1;attempt<=3u;attempt++){
        myy_rwdt_feed();
        if(!i2s_tx_stopped())return false;
        if(apll_open(plan)){
            bool ok=rate_probe(plan.rate,true,true,true);
            apll_close();
            esp_rom_printf("MYYK APLL QUAL RATE=%u ATTEMPT=%u RESULT=%s\n",plan.rate.hz,attempt,ok?"PASS":"FAIL");
            if(ok)return true;
        }else{
            esp_rom_printf("MYYK APLL QUAL RATE=%u ATTEMPT=%u RESULT=OPEN_FAIL\n",plan.rate.hz,attempt);
            /* APLL BUSY may mean another consumer. Do not touch it. */
            return false;
        }
        if(attempt<3u)apll_settle(1000u);
    }
    return false;
}
bool myy_s31_i2s_probe(void){
    unsigned pass=0,dac_low=0,dac_high=0;
    for(unsigned i=0;i<MYY_RATE_COUNT;i++){
        myy_rwdt_feed();
        if(!select_stopped(myy_rates[i].hz))break;
        dac_low|=1u<<i;
        if(rate_probe(myy_rates[i],i!=0,false,false))pass|=1u<<i;
    }
    unsigned highpass=0;
    bool pcnt_ok=pass==0x1fu&&select_stopped(48000u)&&rate_probe(myy_rates[0],false,false,true);
    esp_rom_printf("MYYK PCNT BASELINE_48=%u\\n",(unsigned)pcnt_ok);
    if(pcnt_ok){
        for(unsigned i=0;i<MYY_HIGH_COUNT;i++){
            myy_rwdt_feed();
            if(!select_stopped(myy_high_rates[i].rate.hz))break;
            dac_high|=1u<<i;
            if(high_rate_qualify(myy_high_rates[i]))highpass|=1u<<i;
        }
    }
    myy_rwdt_feed();
    bool soak=false;
    if(highpass==0x0fu&&select_stopped(384000u)&&apll_open(myy_high_rates[3])){
        soak=dma_soak(myy_high_rates[3].rate,true);
        apll_close();
    }
    myy_rwdt_feed();
    bool dac_restore=select_stopped(48000u);
    bool restore=(pass&1u)&&dac_restore&&rate_probe(myy_rates[0],false,false,false);
#if MYY_WAV_PLAYER
    extern void myy_wav_flac32_card_authorize(bool);
    myy_wav_flac32_card_authorize((pass&1u)&&highpass==0x0fu&&soak&&restore);
    esp_rom_printf("MYYK FLAC32 HW_GATE=%u SOURCE=SD_ONLY DECODE=NOT_TESTED OUTPUT=MUTED_ONLY\n",(unsigned)((pass&1u)&&highpass==0x0fu&&soak&&restore));
#endif
    esp_rom_printf("MYYK DAC MULTIRATE LOW_MASK=%02x HIGH_MASK=%02x RESTORE_48=%u HP=OFF ASP=OFF\\n",
        dac_low,dac_high,(unsigned)dac_restore);
    esp_rom_printf("MYYK I2S MULTIRATE PASS_MASK=%02x EXPECT=1f HIGH_MASK=%02x HIGH_EXPECT=0f RESTORE_48=%u SOAK_384=%u PCM_WIRE=UNVERIFIED\\n",
        pass,highpass,(unsigned)restore,(unsigned)soak);
    myy_rwdt_feed();
#if MYY_NORMAL_PLAYER
    normal_low_pass=restore?pass:0;normal_high_pass=restore&&soak?highpass:0;
#endif
    return restore; /* normal tone remains 48k only, even if higher rates fail */
}

/* Core0 owns I2S and DAC; immutable 256-frame stereo pattern.
 * Each check starts a fresh observation window, since DAC I2C operations
 * can span EOFs. No mutable descriptor reuse or DMA ISR required. */
static bool tone_live,tone_fault;
static unsigned tone_eof,tone_lr;
bool myy_s31_i2s_tone_check(unsigned ms){
    if(!tone_live||tone_fault)return false;
    uint32_t begin=0,now=0,first=0,last=0,t=cyc(),raw=0;
    unsigned eof=0,lr=0,polls=0;
    bool ws=(REG_READ(GPIO_IN1_REG)&(1u<<(51-32)))!=0;
    if(!ref_ready()||!ref_now(&begin))goto bad;
    REG_WRITE(CLR,AHB_DMA_OUT_EOF_CH0_INT_CLR|AHB_DMA_OUT_DONE_CH0_INT_CLR);
    now=begin;
    do{
        bool n=(REG_READ(GPIO_IN1_REG)&(1u<<(51-32)))!=0;
        if(n&&!ws){uint32_t stamp;if(!ref_now(&stamp))goto bad;if(!lr)first=stamp;last=stamp;lr++;}
        ws=n;raw=REG_READ(RAW);
        if((raw&MYY_I2S_ERR_MASK)||(REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW))goto bad;
        if(raw&AHB_DMA_OUT_EOF_CH0_INT_RAW){
            uint32_t addr=REG_READ(AHB_DMA_OUT_EOF_DES_ADDR_CH0_REG);
            bool found=false;for(unsigned i=0;i<MYY_I2S_N;i++)if(addr==(uint32_t)(uintptr_t)&desc[i])found=true;
            if(!found)goto bad;
            eof++;REG_WRITE(CLR,AHB_DMA_OUT_EOF_CH0_INT_CLR|AHB_DMA_OUT_DONE_CH0_INT_CLR);
        }
        if(!within(t,(ms+50u)*320000u))goto bad;
        if((++polls&31u)==0u&&!ref_now(&now))goto bad;
    }while((uint32_t)(now-begin)<ms*16000u);
    tone_eof+=eof;tone_lr+=lr;
    /* Short polled window must have data progression and near-48k LRCLK.
     * Tolerate a few missed GPIO edges; boot qualification is stricter. */
    if(eof+1u<ms/4u||eof>ms/4u+2u||lr<2||myy_i2s_rate(lr,1,last-first)<46560u||
       myy_i2s_rate(lr,1,last-first)>49440u)goto bad;
    myy_rwdt_feed();return true;
bad:
    tone_fault=true;return false;
}
extern bool myy_s31_dac_tone_open(unsigned);
extern bool myy_s31_dac_tone_close(void);
extern void myy_s31_dac_hold_reset(void);
bool myy_s31_tone_run(unsigned volume,unsigned channel){
    extern unsigned myy_s31_stream_state(void);
    if(!volume||channel>2u||myy_s31_stream_state()!=2u)return false;
    tone_channel=channel;
    if(!select_stopped(48000u)){esp_rom_printf("MYYK ANALOG BLOCKED RATE_RESTORE_FAIL\n");return false;}
    tone_fault=false;tone_live=false;tone_eof=tone_lr=0;
    myy_rwdt_feed();
    if(!ref_ready()||!config(myy_rates[0],false)){stop(false);myy_s31_dac_hold_reset();return false;}
    dma_config(true,false);
    route(50,IO_MUX_GPIO50_REG,I2S1_O_SD_PAD_OUT_IDX);
    route(51,IO_MUX_GPIO51_REG,I2S1_O_WS_PAD_OUT_IDX);
    route(52,IO_MUX_GPIO52_REG,I2S1_O_BCK_PAD_OUT_IDX);
    REG_SET_BIT(AHB_DMA_OUT_LINK_CH0_REG,AHB_DMA_OUTLINK_START_CH0);
    REG_SET_BIT(TX,I2S_TX_START);tone_live=true;
    bool ok=myy_s31_i2s_tone_check(40);
    esp_rom_printf("MYYK ANALOG START RATE=48000 FREQ=1000 SLOT=%u PEAK=%08x ATTEN=%02x\n",channel,MYY_TONE_PEAK,myy_tone_volume(volume));
    bool opened=ok&&myy_s31_dac_tone_open(volume);
    ok=opened;
    if(opened){
        for(unsigned i=0;i<MYY_TONE_PLAY_MS/30u&&ok;i++)ok=myy_s31_i2s_tone_check(30);
        /* A live clock fault cannot guarantee a PCM mute ramp. Assert
         * hardware reset immediately; do not keep HP on awaiting a ramp. */
        if(ok){bool closed=myy_s31_dac_tone_close();ok=closed&&!tone_fault;}
        else myy_s31_dac_hold_reset();
    }
    if(!ok)myy_s31_dac_hold_reset();
    stop(true);tone_live=false;
    myy_rwdt_feed();
    esp_rom_printf("MYYK ANALOG RESULT=%s SLOT=%u EOF=%u LR=%u CLOCK_FAULT=%u SHUTDOWN=%s I2S=STOPPED OUTPUT_MEASURED=NO\n",
                   ok?"PASS":"FAIL",channel,tone_eof,tone_lr,(unsigned)tone_fault,ok?"PDN_DONE":"RESET_LOW");
    return ok;
}

/* 0.09.7: Core0 foreground produces/validates PCM in a bounded SRAM pool.
 * EOF ISR swaps immutable buffer addresses; Core1 remains display-only. */
#include "audio_rt.h"
#include "pcm_engine.h"
#include "pcm_crc_fast.h"
#include "audio_dsp.h"
#include "pcm_verify_async.h"
#include "hires_qualification.h"
#include "idle_runtime.h"
#include "ahead_policy.h"
#include "thread_runtime.h"
#if MYY_WAV_PLAYER
#include "wav_source.h"
#include "source_control.h"
#if MYY_WAV_CONTINUOUS
#include "wav_successor.h"
#endif
#ifndef MYY_SOURCE_ANALOG
#define MYY_SOURCE_ANALOG 0
#endif
#ifndef MYY_SOURCE_ANALOG_HIGH
#define MYY_SOURCE_ANALOG_HIGH 0
#endif
#ifndef MYY_WAV_ANALOG
#define MYY_WAV_ANALOG 0
#endif
#include "sd_resident.h"
#endif
#ifndef MYY_HIRES_FLAC_PRIME
#define MYY_HIRES_FLAC_PRIME 0
#endif
#ifndef MYY_PCM_INJECT_STARVE
#define MYY_PCM_INJECT_STARVE 0
#endif
#include "soc/clic_reg.h"
#include "soc/interrupt_core0_reg.h"
#define AUDIO_IRAM __attribute__((section(".iram1.myy_audio")))
#define AUDIO_IE (*(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_IE_REG(MYY_AUDIO_IRQ))
#define AUDIO_ATTR (*(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_ATTR_REG(MYY_AUDIO_IRQ))
#define AUDIO_CTL (*(volatile uint8_t *)(uintptr_t)BYTE_CLIC_INT_CTL_REG(MYY_AUDIO_IRQ))
#define AUDIO_MAP INTERRUPT_CORE0_AHB_PDMA_OUT_CH0_INTR_MAP_REG
#define AUDIO_ACK (AHB_DMA_OUT_EOF_CH0_INT_CLR|AHB_DMA_OUT_DONE_CH0_INT_CLR)
#define AUDIO_MASK (AHB_DMA_OUT_EOF_CH0_INT_RAW|MYY_I2S_ERR_MASK)
static _Alignas(64) volatile uint32_t stream_buf[MYY_PCM_POOL][MYY_STREAM_WORDS];
static volatile myy_stream_ring stream_ring;
static volatile uint32_t pcm_ready,pcm_tag[MYY_PCM_POOL];
static uint32_t pcm_crc[MYY_PCM_POOL],crc_table[8][256],crc_shift[8][16],pcm_verified;
static volatile uint32_t pcm_min_ahead,pcm_underrun;
static uint32_t pcm_producer_max,pcm_producer_calls,pcm_refill_calls,pcm_crc_bad;
static uint64_t prof_producer_wall,prof_producer_irq;
static uint32_t wide_fill_max,wide_fill_calls,wide_wait_calls,wide_fill_low,wide_pump_max;
static uint64_t wide_fill_cycles,wide_pump_cycles;
static uint32_t prof_poll_last,prof_poll_gap,prof_poll_calls;
void myy_s31_audio_mem_profile(void){
    esp_rom_printf("MYYK MEM AUDIO PCM_POOL=%u DMA_DESC=%u SILENCE=%u CRC_TABLE=%u CRC_SHIFT=512 TAGS=%u CRC_ARRAY=%u\n",
        (unsigned)sizeof(stream_buf),(unsigned)sizeof(desc),(unsigned)sizeof(silence),(unsigned)sizeof(crc_table),(unsigned)sizeof(pcm_tag),(unsigned)sizeof(pcm_crc));
}
static volatile unsigned stream_state; /* 0 idle,1 active suite,2 pass,3 fail,4 cancel */
static volatile unsigned irq_fault,irq_count,irq_empty,stream_raw,stream_hung,stream_bad;
static volatile uint32_t irq_max_gap,irq_max_cycles,irq_last,stream_last_progress,stream_max_pending;
static volatile uint64_t irq_busy_cycles;
extern volatile uint32_t myy_audio_trap_stats[4];
static myy_audio_time stream_time,stream_cpu;
static unsigned stream_case,stream_pass_mask,stream_rate,stream_seconds;
static uint32_t stream_deadline;
static uint32_t saved_map,saved_mstatus;
static uint8_t saved_attr,saved_ctl;
static bool irq_owned;
#if MYY_WAV_PLAYER
static myy_wav_source wav_src;
static uint64_t flac_prime_report_at;
static _Alignas(4) uint8_t wav_raw[MYY_I2S_FRAMES*8u];
static uint32_t wav_words[MYY_STREAM_WORDS];
static uint32_t wav_data_crc,wav_slot_crc,wav_end_block;
static myy_audio_dsp audio_dsp;
static unsigned dsp_eq_preset,dsp_balance;
void myy_s31_dsp_set_eq(unsigned preset){
    dsp_eq_preset=preset<MYY_DSP_EQ_COUNT?preset:0u;
    myy_dsp_configure(&audio_dsp,stream_rate,dsp_eq_preset,dsp_balance);
}
void myy_s31_dsp_set_balance(unsigned bal){
    dsp_balance=bal<MYY_DSP_BAL_COUNT?bal:0u;
    myy_dsp_configure(&audio_dsp,stream_rate,dsp_eq_preset,dsp_balance);
}
static bool wav_mode,wav_prefix,wav_analog,wav_eof,wav_resume_pending,source_tail_rejected;
static bool wav_hires_pipeline;
static unsigned hires_prefill,hires_submits,hires_waits;

static volatile bool wav_hp_armed;
static myy_source_control source_ctl;
static unsigned wav_error,wav_pace_hz,source_result;
static unsigned source_dac_open_us,source_dac_close_us,source_dac_volume_max_us;
static uint32_t source_active_poll_gap;
static bool source_exclude_gap;
static bool source_seek_pending,source_keep_decoder;
#if MYY_MP3_PLAYER && MYY_NORMAL_PLAYER
static EXT_RAM_BSS_ATTR fs_entry source_open_entry;
static unsigned source_open_slices,source_open_max_us;
#endif
static uint32_t source_generation; /* Core0 playback segment epoch, not library index */
static unsigned source_seek_steps,source_seek_permille,source_index_slices,source_index_max_us;
static uint64_t source_index_total_us;
static uint64_t source_offset;
#ifndef MYY_MP3_GAPLESS_TRIM
#define MYY_MP3_GAPLESS_TRIM 0
#endif
#if MYY_WAV_CONTINUOUS
static myy_wav_successor cross_next;
static bool cross_used,cross_notice,cross_tail_aligned;
static unsigned cross_index,cross_from_format,cross_from_md5;
static uint32_t cross_offer_at,cross_previous_gen;
static uint64_t cross_previous_frames,cross_previous_offset,cross_previous_duration;
/* Sum of fully produced tracks before the immediately previous track. */
static uint64_t cross_older_frames;
static uint32_t cross_boundaries;
static void cross_reset(void){
#if MYY_FLAC_CONTINUOUS
    myy_flac_successor_cancel();
#endif
    cross_next.ready=false;cross_used=cross_notice=cross_tail_aligned=false;cross_offer_at=0;cross_older_frames=0;cross_boundaries=0;}
/* At most one unacknowledged transition. A prior boundary must also be
 * CRC-retired before overwriting its bookkeeping. Core0 owns all fields. */
static bool cross_can_join(void){
    return !cross_notice&&(!cross_used||source_ctl.retired_track.generation==source_generation)&&cross_boundaries<UINT32_MAX;
}
static bool cross_join(unsigned first,unsigned *frames,myy_track_span *span){
    unsigned head=MYY_I2S_FRAMES-first;
    if(!head||!cross_can_join()||!cross_next.ready||
#if !MYY_CROSS_FORMAT
       wav_src.mp3!=cross_next.mp3||wav_src.flac!=cross_next.flac||
#endif
       !wav_analog||wav_prefix||source_ctl.hold||source_ctl.paused||irq_fault||
       !myy_wav_same_spec(wav_src.info,cross_next.info)||!myy_source_cross_exhausted(&wav_src))return false;
    unsigned old_format=wav_src.mp3?3u:wav_src.flac?2u:1u,old_md5=wav_src.flac_md5_status;
    uint64_t old_frames=wav_src.frames-source_offset,old_duration=myy_wav_duration_frames(&wav_src);
    uint64_t old_audible_offset=myy_wav_audible_position(&wav_src,source_offset);
#if MYY_FLAC_CONTINUOUS
    if(cross_next.flac){
        if(!myy_flac_successor_take(&wav_src,&cross_next.entry,head,cross_next.raw)){cross_next.ready=false;return false;}
        cross_next.ready=false;
    }else
#endif
#if MYY_MP3_CONTINUOUS && MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME
    if(cross_next.mp3){
        if(!myy_mp3_successor_take(&wav_src,&cross_next.entry,head)){cross_next.ready=false;return false;}
        cross_next.ready=false;
    }else
#endif
    {
        myy_wav_source next={0};
        if(cross_next.mp3||cross_next.flac)return false;
        if(!myy_wav_successor_take(&cross_next,&next,head)){cross_next.ready=false;return false;}
        myy_wav_close(&wav_src);wav_src=next;
    }
    if(cross_used)cross_older_frames+=cross_previous_frames;
    cross_boundaries++;
    cross_previous_gen=source_generation;cross_previous_offset=old_audible_offset;
    cross_previous_frames=old_frames;cross_previous_duration=old_duration;
    cross_index=cross_next.index;cross_from_format=old_format;cross_from_md5=old_md5;source_offset=myy_wav_begin(&wav_src);
    source_generation=myy_track_next(source_generation);
    for(unsigned i=0;i<head*2u;i++)wav_words[first*2u+i]=cross_next.words[i];
    *span=(myy_track_span){first?cross_previous_gen:source_generation,(uint16_t)(first?first:head),(uint16_t)(first?head:0u)};
    *frames=first+head;cross_used=cross_notice=true;cross_tail_aligned=false;wav_eof=wav_src.frames==myy_wav_end(&wav_src);
    return true;
}
#endif
#if MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME
static uint32_t next_prime_last;
static unsigned next_prime_hits_start;
#endif
static bool sd_test_request;
static bool source_launch(void);
static bool source_wide_muted(void){return wav_src.flac&&wav_src.info.bits==32u&&wav_src.info.rate==384000u&&myy_wav_hires_flac_supported(&wav_src)&&myy_sd_resident_flac32_ready();}
#if MYY_MP3_PLAYER && MYY_NORMAL_PLAYER
static bool source_start_finish(const fs_entry *,unsigned,bool,unsigned);
static bool source_open_reject(const fs_entry *,st_service *);
#endif
extern bool myy_s31_dac_wav_open(void),myy_s31_dac_wav_close(void),myy_s31_dac_source_volume(unsigned);
extern bool myy_s31_dac_is_ready(void),myy_s31_dac_prepare(void);
static uint32_t wav_crc_bytes(uint32_t c,const uint8_t *p,unsigned n){
    return myy_crc_fast_bytes(crc_table,c,p,n);
}
#endif

static inline uint32_t audio_lock(void){uint32_t s;__asm__ volatile("csrrci %0,mstatus,8":"=r"(s)::"memory");return s;}
static inline void audio_unlock(uint32_t s){if(s&8u)__asm__ volatile("csrsi mstatus,8":::"memory");}
unsigned myy_s31_stream_state(void){return stream_state;}
/* Owner Core0 only, publish through the thread window interface. */
uint32_t myy_s31_stream_384_progress(void){return stream_state==1u&&stream_rate==384000u?stream_ring.completed+1u:0u;}
/* No floating point, logging, timer snapshot or DAC/I2C calls in the ISR. */
/* Only foreground calls these routines. An ISR cannot consume a block
 * until all payload, CRC and tag writes have been published. */
#if MYY_WAV_PLAYER
/* Cache-only fast path: poll/submit while PCM production continues from
 * resident windows. Single SD request outstanding; no synchronous demand join. */
static void hires_pump(void){
    if(!wav_hires_pipeline||!wav_src.live||wav_eof||source_ctl.hold||irq_fault)return;
    uint32_t at=cyc();
    if(myy_sd_resident_async_poll()==MYY_SD_AHEAD_ERROR)return;
    if(myy_sd_resident_hires_prefetch(wav_src.handle))hires_submits++;
    uint32_t dt=cyc()-at;wide_pump_cycles+=dt;if(dt>wide_pump_max)wide_pump_max=dt;
}
#endif
static bool pcm_fill(uint32_t block){
    unsigned slot=MYY_PCM_INDEX(block);uint32_t crc=~0u;
#if MYY_WAV_PLAYER
    if(wav_mode){
        unsigned frames=0;uint32_t full_crc=0;bool full_pair=false;
#if MYY_WAV_CONTINUOUS
        myy_track_span span={0};bool crossed=false;
#endif
        if(!wav_prefix&&!wav_eof&&!source_ctl.hold){
            uint64_t end=myy_wav_end(&wav_src);
            if(wav_src.frames>=end||wav_src.frames<myy_wav_begin(&wav_src))return false;
            uint64_t remain=end-wav_src.frames;
            unsigned limit=remain>MYY_I2S_FRAMES?MYY_I2S_FRAMES:(unsigned)remain;
            wav_error=myy_wav_read_limit(&wav_src,wav_raw,wav_words,&frames,limit);
            if(wav_error||!frames){
                /* Reject only a malformed final FLAC block. Drain verified PCM
                 * and use normal mute/PDN shutdown. Never publish partial PCM. */
                if(!wav_src.flac||wav_error!=WAV_FORMAT||wav_src.flac_md5_status==3u||remain>(uint64_t)wav_src.flac_max_block+MYY_I2S_FRAMES||!wav_src.flac_max_block)return false;
                source_tail_rejected=true;frames=0;wav_eof=true;wav_end_block=block;
#if MYY_WAV_CONTINUOUS
                cross_tail_aligned=false;cross_next.ready=false;
#endif
            }else{
            bool dsp_on=myy_dsp_active(&audio_dsp);
            if(dsp_on)myy_dsp_process(&audio_dsp,wav_words,frames);
            /* Full 32-bit stereo blocks have exactly the DMA byte layout.
             * Hash the source once, append its CRC algebraically and retain
             * independent post-DMA verification. All other inputs use fallback. */
            full_pair=!dsp_on&&frames==MYY_I2S_FRAMES&&wav_src.flac&&wav_src.info.bits==32u&&wav_src.info.channels==2u&&
                myy_crc_full_pair_copy(crc_table,crc_shift,&wav_data_crc,&wav_slot_crc,wav_raw,wav_words,stream_buf[slot],&full_crc);
            if(!full_pair&&!(!dsp_on&&wav_src.flac&&wav_src.info.bits==32u&&wav_src.info.channels==2u&&
                 myy_crc_equal_pcm(crc_table,&wav_data_crc,&wav_slot_crc,wav_raw,wav_words,frames*8u))){
                wav_data_crc=wav_crc_bytes(wav_data_crc,wav_raw,frames*wav_src.info.align);
                wav_slot_crc=myy_crc_fast_bytes(crc_table,wav_slot_crc,(const uint8_t *)wav_words,frames*8u);
            }
            if(wav_src.frames==myy_wav_end(&wav_src)){wav_eof=true;wav_end_block=block+1u;
#if MYY_WAV_CONTINUOUS
                cross_tail_aligned=frames==MYY_I2S_FRAMES;
#endif
            }
            }
        }
#if MYY_WAV_CONTINUOUS
        /* Partial final block: append B. Aligned final block: start B in
         * the immediately following block, before any tail silence is queued. */
        if(wav_eof&&!source_tail_rejected&&!wav_src.flac_trailing_bytes&&((frames&&wav_end_block==block+1u)||(!frames&&cross_tail_aligned&&wav_end_block==block))){
            unsigned first=frames;
            crossed=cross_join(first,&frames,&span);
            if(crossed){
                unsigned head=frames-first;
                wav_data_crc=wav_crc_bytes(wav_data_crc,cross_next.raw,head*wav_src.info.align);
                for(unsigned i=first*2u;i<frames*2u;i++)wav_slot_crc=myy_crc_fast_word(crc_table,wav_slot_crc,wav_words[i]);
                if(wav_eof)wav_end_block=block+1u;
            }
        }
        if(crossed){if(!myy_source_publish_spans(&source_ctl,block,span))return false;}
        else
#endif
        if(!myy_source_publish(&source_ctl,block,frames))return false;
        if(full_pair){
            /* Full source block cannot cross-join (no room for successor). */
            /* Fused copy already wrote the unpublished slot. */
            crc=~full_crc;
        }else for(unsigned i=0;i<MYY_STREAM_WORDS;i+=2u){
            uint32_t a=i<frames*2u?wav_words[i]:0u,b=i+1u<frames*2u?wav_words[i+1u]:0u;
            stream_buf[slot][i]=a;stream_buf[slot][i+1u]=b;
            crc=myy_crc_fast_pair(crc_table,crc,a,b);
        }
    }else
#endif
    for(unsigned w=0;w<MYY_STREAM_WORDS;w++){
        uint32_t v=myy_stream_word(block,w);stream_buf[slot][w]=v;
        crc=myy_crc_fast_word(crc_table,crc,v);
    }
    pcm_crc[slot]=~crc;pcm_tag[slot]=block;FENCE();pcm_ready=block+1u;FENCE();return true;
}
static bool pcm_check(uint32_t block){
    unsigned slot=MYY_PCM_INDEX(block);
    return pcm_tag[slot]==block&&myy_crc_fast_block(crc_table,stream_buf[slot])==pcm_crc[slot];
}
static AUDIO_IRAM void stream_fault(unsigned reason){
    if(!irq_fault)irq_fault=reason;
    REG_WRITE(AHB_DMA_OUT_INT_ENA_CH0_REG,0);AUDIO_IE=0;
#if MYY_WAV_PLAYER
    /* Hardware reset immediately on live analog DMA fault, before stopping
     * clocks. No I2C or non-IRAM call from this interrupt path. */
    if(wav_hp_armed){REG_WRITE(GPIO_OUT1_W1TC_REG,1u<<(53u-32u));FENCE();}
#endif
    REG_CLR_BIT(TX,I2S_TX_START);FENCE();
}
void AUDIO_IRAM myy_s31_audio_irq(void){
    uint32_t begin=cyc(),gap=begin-irq_last;irq_last=begin;
    if(gap>irq_max_gap)irq_max_gap=gap;
    irq_count++;
    uint32_t raw=REG_READ(RAW);stream_raw|=raw;
    stream_hung|=(REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW)!=0;
    if(stream_state!=1u||irq_fault||(raw&MYY_I2S_ERR_MASK)||stream_hung){stream_fault(1);return;}
    /* Acknowledge first: EOF during refill must remain pending. Owner bits,
     * not number of interrupts, identify blocks safe to rewrite. */
    REG_WRITE(CLR,AUDIO_ACK);FENCE();
    unsigned pending=0;
    for(unsigned i=0;i<MYY_I2S_N;i++)if(!(desc[i].ctrl&MYY_STREAM_OWNER))pending++;
    if(pending>stream_max_pending)stream_max_pending=pending;
    if(pending>=MYY_I2S_N-1u){stream_fault(2);return;}
    if(!pending)irq_empty++;
    for(unsigned n=0;n<pending;n++){
        unsigned completed=stream_ring.completed,i=completed%MYY_I2S_N;
        FENCE();uint32_t ctrl=desc[i].ctrl;
        if((ctrl&MYY_STREAM_OWNER)||stream_ring.block[i]!=completed){stream_fault(3);return;}
        if((ctrl&~MYY_STREAM_OWNER)!=(MYY_I2S_CTRL&~MYY_STREAM_OWNER)||
           desc[i].buf!=(uint32_t)(uintptr_t)stream_buf[MYY_PCM_INDEX(completed)]||
           desc[i].next!=(uint32_t)(uintptr_t)&desc[(i+1u)%MYY_I2S_N]){stream_fault(4);return;}
        uint32_t next=completed+MYY_I2S_N,ready=pcm_ready;
        FENCE();
        if(!myy_pcm_ready_for(ready,next)){pcm_underrun++;stream_fault(7);return;}
        if(pcm_tag[MYY_PCM_INDEX(next)]!=next){stream_fault(8);return;}
        uint32_t ahead=ready-next-1u;if(ahead<pcm_min_ahead)pcm_min_ahead=ahead;
        desc[i].buf=(uint32_t)(uintptr_t)stream_buf[MYY_PCM_INDEX(next)];FENCE();
        if((REG_READ(RAW)&MYY_I2S_ERR_MASK)||(REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW)){
            stream_fault(6);return;
        }
        stream_ring.block[i]=next;
        desc[i].ctrl=MYY_I2S_CTRL;FENCE();stream_ring.completed=completed+1u;FENCE();stream_last_progress=cyc();
    }
    uint32_t spent=cyc()-begin;if(spent>irq_max_cycles)irq_max_cycles=spent;
    irq_busy_cycles+=spent;
}
/* Independent post-DMA verifier. Only the muted wide diagnostic enables
 * it. No work in the ISR and no DMA buffer reuse before a check result. */
static myy_pcm_verify_queue pcm_vq;
static bool pcm_vq_mode;
static atomic_uint pcm_vq_core1;
static unsigned pcm_vq_help,pcm_vq_wait,pcm_vq_cached;
static unsigned wide_ui_runs,wide_ui_defers;
bool myy_s31_wide_ui_admit(uint32_t now,uint32_t last){
    if(!pcm_vq_mode||stream_state!=1u)return true;
    uint32_t done=stream_ring.completed;FENCE();
    bool due=myy_wide_ui_due(pcm_ready-done,now,last);
    if(due)wide_ui_runs++;else wide_ui_defers++;
    return due;
}
static bool pcm_core1_check(uint32_t block){
    bool ok=pcm_check(block);
    atomic_fetch_add_explicit(&pcm_vq_core1,1u,memory_order_relaxed);
    return ok;
}
void myy_s31_pcm_verify_worker(void){
    if(myy_verify_pending(&pcm_vq))(void)myy_verify_step(&pcm_vq,pcm_core1_check);
}
bool myy_s31_pcm_verify_pending(void){return myy_verify_pending(&pcm_vq);}
static void pcm_vq_offer(uint32_t done){
    if(pcm_vq_mode&&myy_verify_publish(&pcm_vq,done))myy_s31_idle_kick_render();
}
static unsigned pcm_vq_check(uint32_t block){
    if(!pcm_vq_mode)return pcm_check(block)?MYY_VERIFY_GOOD:MYY_VERIFY_BAD;
    unsigned r=myy_verify_result(&pcm_vq,block);
    if(r!=MYY_VERIFY_WAIT){pcm_vq_cached++;return r;}
    if(myy_verify_step(&pcm_vq,pcm_check))pcm_vq_help++;
    r=myy_verify_result(&pcm_vq,block);
    if(r==MYY_VERIFY_WAIT)pcm_vq_wait++;
    return r;
}
static bool pcm_vq_stop(void){
    myy_verify_disable(&pcm_vq);
    uint32_t start=cyc();
    do{
        if(myy_verify_claim(&pcm_vq)){myy_verify_release(&pcm_vq);return true;}
    }while((uint32_t)(cyc()-start)<640000u);
    return false;
}
/* Producer does bounded work per poll. Recycle only after ISR has moved
 * the DMA descriptor away from this buffer. Validate before overwriting. */
static void pcm_produce(void){
    uint32_t key0=audio_lock();uint32_t start=cyc();uint64_t irq0=irq_busy_cycles;audio_unlock(key0);
    unsigned count=0;
    uint32_t initial_done=stream_ring.completed;FENCE();pcm_vq_offer(initial_done);
#if MYY_WAV_PLAYER
    unsigned wide_burst=0;
    unsigned wide_initial=wav_src.flac_wide_steps;
    bool wide=wav_mode&&wav_hires_pipeline&&wav_src.flac&&wav_src.info.bits==32u;
    if(wav_mode){if(wav_hires_pipeline)hires_pump();else (void)myy_sd_resident_async_poll();}
#endif
    while(count<MYY_PCM_POOL&&!irq_fault){
        uint32_t ready=pcm_ready,done=stream_ring.completed;FENCE();
        pcm_vq_offer(done);
#if MYY_WAV_PLAYER
        /* Even with a full PCM queue, advance the next wide frame if the
         * current decoded samples cannot satisfy another block. */
        if(wav_mode&&wav_hires_pipeline&&wav_src.flac&&wav_src.info.bits==32u&&
           !wav_prefix&&!wav_eof&&!source_ctl.hold){
            uint64_t left=myy_wav_end(&wav_src)-wav_src.frames;
            unsigned frames=left>MYY_I2S_FRAMES?MYY_I2S_FRAMES:(unsigned)left;
            bool decoded=false;
            unsigned steps_before=wav_src.flac_wide_steps;
            wav_result e=myy_wav_hires_wide_step(&wav_src,frames,&decoded);
            if(e){wav_error=e;uint32_t key=audio_lock();stream_fault(9);audio_unlock(key);break;}
            if(!decoded){
                wide_wait_calls++;hires_pump();
                /* Avoid a full UI/root round trip per productive slice.
                 * Stop on a cache wait, elapsed budget, or slice cap. */
                if(myy_wide_burst_continue(steps_before,wav_src.flac_wide_steps,++wide_burst,cyc()-start,pcm_ready-stream_ring.completed))continue;
                break;
            }
        }
#endif
        ready=pcm_ready;done=stream_ring.completed;FENCE();
        pcm_vq_offer(done);
        if(!myy_pcm_can_produce(ready,done))break;
#if MYY_WAV_PLAYER
        /* Let the split-phase transfer progress at root safe points while the
         * PCM reserve is healthy. At low water demand may join synchronously. */
        if(wav_mode&&!wav_prefix&&!wav_eof&&!source_ctl.hold){
            if(wav_hires_pipeline){
                uint64_t left=myy_wav_end(&wav_src)-wav_src.frames;
                unsigned frames=left>MYY_I2S_FRAMES?MYY_I2S_FRAMES:(unsigned)left;
                if(!myy_wav_hires_ready(&wav_src,frames)){
                    hires_waits++;hires_pump();break; /* no retire, no cursor advance */
                }
            }else if(myy_sd_resident_async_defer(ready-done,stream_rate))break;
        }
#endif
        uint32_t fill_at=cyc();
        uint32_t old=ready-MYY_PCM_POOL;
        unsigned verified=old==pcm_verified?pcm_vq_check(old):MYY_VERIFY_BAD;
        if(verified==MYY_VERIFY_WAIT)break; /* worker still owns oldest slot */
        if(old!=pcm_verified||verified!=MYY_VERIFY_GOOD){
            pcm_crc_bad++;stream_bad++;if(old==pcm_verified)pcm_verified++;uint32_t key=audio_lock();stream_fault(5);audio_unlock(key);break;
        }
#if MYY_WAV_PLAYER
        if(wav_mode&&!myy_source_retire(&source_ctl,old)){uint32_t key=audio_lock();stream_fault(9);audio_unlock(key);break;}
#endif
        pcm_verified++;
        if(!pcm_fill(ready)){uint32_t key=audio_lock();stream_fault(9);audio_unlock(key);break;}
        count++;
        uint32_t fill_dt=cyc()-fill_at;wide_fill_cycles+=fill_dt;wide_fill_calls++;if(fill_dt>wide_fill_max)wide_fill_max=fill_dt;
        uint32_t depth=pcm_ready-stream_ring.completed;if(depth<wide_fill_low)wide_fill_low=depth;
#if MYY_WAV_PLAYER
        if(wav_mode){if(wav_hires_pipeline){if(!wide||!(count&3u))hires_pump();}else (void)myy_sd_resident_async_poll();}
        /* Bound foreground work; already-published blocks remain DMA-owned. */
        if(wav_mode&&!wav_prefix&&!wav_eof&&!source_ctl.hold&&
           (wide?myy_wide_refill_yield(count,pcm_ready-stream_ring.completed,cyc()-start):
           myy_pcm_refill_yield(count,pcm_ready,stream_ring.completed,cyc()-start)))break;
#endif
    }
    if(count)pcm_refill_calls++;
#if MYY_WAV_PLAYER && MYY_HIRES_FLAC_PRIME
    /* Earlier private-bank work is bounded, cache-only and restricted to a
     * full PCM queue. Keep the verified fast fallback if the stage misses or
     * cannot finish before the old frame is consumed. */
    if(!irq_fault&&wav_mode&&!wav_hires_pipeline&&wav_src.flac&&!wav_prefix&&!wav_eof&&!source_ctl.hold&&!source_ctl.paused&&
       myy_early_schedule_ok(wav_src.info.bits,stream_rate,pcm_ready-stream_ring.completed,count,cyc()-start,wav_src.flac_early_max_cycles)&&myy_wav_early_prime_ready(&wav_src)){
        if(myy_wav_early_prime_step(&wav_src)){count++;(void)myy_sd_resident_async_poll();}
    }
    /* Full queue only, short old-frame tail, observed cost plus reserve.
     * Guarded fast legacy prime completes before the next PCM demand.
     * Do not schedule experimental multi-poll prime in this narrow window. */
    if(!irq_fault&&wav_mode&&wav_src.flac&&!wav_prefix&&!wav_eof&&!source_ctl.hold&&!source_ctl.paused&&
       (wav_hires_pipeline?(wav_src.info.bits!=32u&&wav_src.frame_pos==wav_src.frame_count):myy_wav_legacy_prime_ready(&wav_src))&&wav_src.frames<myy_wav_end(&wav_src)){
        uint32_t queued=pcm_ready-stream_ring.completed;
        unsigned reserve=myy_ahead_reserve_us(stream_rate,queued);
        unsigned observed=wav_src.flac_max_cycles/320u;
        unsigned prime_observed=wav_src.flac_prime_max_cycles/320u;
        if(prime_observed>observed)observed=prime_observed;
        if(count||queued!=MYY_PCM_POOL)wav_src.flac_prime_queue++;
        else if(!observed||reserve<8000u||observed>(reserve-8000u)/2u)wav_src.flac_prime_budget++;
        else if(wav_hires_pipeline&&!wav_analog){
            bool primed=false;uint32_t at=cyc();wav_src.flac_prime_attempts++;
            wav_result e=myy_wav_hires_prime(&wav_src,&primed);uint32_t dt=cyc()-at;
            wav_src.flac_prime_cycles+=dt;if(dt>wav_src.flac_prime_max_cycles)wav_src.flac_prime_max_cycles=dt;
            if(primed){count++;hires_pump();}
            else if(!e)wav_src.flac_prime_cache_miss++;
            if(e){wav_error=e;uint32_t key=audio_lock();stream_fault(9);audio_unlock(key);}
        }else if(myy_wav_legacy_prime(&wav_src)){count++;(void)myy_sd_resident_async_poll();}
    }
#endif
    uint32_t last_done=stream_ring.completed;FENCE();pcm_vq_offer(last_done);
    uint32_t key1=audio_lock();uint32_t elapsed=cyc()-start;uint64_t overlap=irq_busy_cycles-irq0;audio_unlock(key1);
    prof_producer_wall+=elapsed;prof_producer_irq+=overlap;
    if(count
#if MYY_WAV_PLAYER
       ||(wav_mode&&wav_src.flac_wide_steps!=wide_initial)
#endif
       ){pcm_producer_calls++;
        if(elapsed>pcm_producer_max)pcm_producer_max=elapsed;}
}
#if MYY_WAV_PLAYER
static void flac_prime_report(const char *scope){
    unsigned queued=pcm_ready-stream_ring.completed;
    esp_rom_printf("MYYK FLAC PRIME %s ENABLED=%u PRIMED=%u TOTAL=%u TRY=%u MISS=%u ROLLBACK=%u UNSUP=%u QUEUE=%u BUDGET=%u MAX_US=%u AVG_US=%u PCM=%u\n",scope,(unsigned)MYY_HIRES_FLAC_PRIME,wav_src.flac_primed_blocks,wav_src.flac_blocks,wav_src.flac_prime_attempts,wav_src.flac_prime_cache_miss,wav_src.flac_prime_rollback,wav_src.flac_prime_unsupported,wav_src.flac_prime_queue,wav_src.flac_prime_budget,wav_src.flac_prime_max_cycles/320u,wav_src.flac_prime_attempts?(unsigned)(wav_src.flac_prime_cycles/((uint64_t)wav_src.flac_prime_attempts*320u)):0u,queued);
}
#endif
static bool audio_irq_claim(void){
    saved_mstatus=audio_lock();
    if(AUDIO_IE){audio_unlock(saved_mstatus);return false;}
    saved_map=REG_READ(AUDIO_MAP);saved_attr=AUDIO_ATTR;saved_ctl=AUDIO_CTL;
    REG_SET_FIELD(AUDIO_MAP,INTERRUPT_CORE0_AHB_PDMA_OUT_CH0_INTR_MAP,MYY_AUDIO_IRQ);
    AUDIO_ATTR=0;AUDIO_CTL=0x3fu;FENCE();irq_owned=true;
    return true; /* MIE remains off until all descriptor state is published */
}
static void audio_irq_release(void){
    if(!irq_owned)return;
    (void)audio_lock();AUDIO_IE=0;REG_WRITE(AHB_DMA_OUT_INT_ENA_CH0_REG,0);FENCE();
    REG_WRITE(AUDIO_MAP,saved_map);AUDIO_ATTR=saved_attr;AUDIO_CTL=saved_ctl;FENCE();
    irq_owned=false;audio_unlock(saved_mstatus);
}
static bool stream_begin_case(void){
    /* Refuse to reuse buffers if an earlier verifier is genuinely stuck. */
    if(!myy_verify_reset(&pcm_vq,0))return false;
    pcm_vq_mode=false;pcm_vq_help=pcm_vq_wait=pcm_vq_cached=0;wide_ui_runs=wide_ui_defers=0;
    atomic_store_explicit(&pcm_vq_core1,0,memory_order_relaxed);
    myy_audio_case job;
#if MYY_WAV_PLAYER
    if(wav_mode)job=(myy_audio_case){(unsigned)wav_src.info.rate,0};else
#endif
    job=myy_audio_cases[stream_case];
    stream_rate=job.rate;stream_seconds=job.seconds;
    myy_rate_plan plan={0};bool high=false;unsigned hi=0;
    for(unsigned i=0;i<MYY_RATE_COUNT;i++)if(myy_rates[i].hz==job.rate)plan=myy_rates[i];
    for(unsigned i=0;i<MYY_HIGH_COUNT;i++)if(myy_high_rates[i].rate.hz==job.rate){plan=myy_high_rates[i].rate;high=true;hi=i;}
#if MYY_WAV_PLAYER
    if(!wav_mode)
#endif
    esp_rom_printf("MYYK STREAM START RATE=%u SECONDS=%u CASE=%u/%u MODE=EOF_IRQ_POOL DIGITAL_ONLY\n",job.rate,job.seconds,stream_case+1u,(unsigned)MYY_AUDIO_CASES);
    if(MYY_PCM_INJECT_STARVE)esp_rom_printf("MYYK PCM FAULT INJECTION STARVE DIGITAL_ONLY\n");
    if(!plan.hz||!ref_ready()||!select_stopped(job.rate))return false;
    if(high&&!apll_open(myy_high_rates[hi])){(void)select_stopped(48000u);return false;}
    if(!config(plan,high)){stop(false);apll_close();(void)select_stopped(48000u);return false;}
    dma_config(false,false);
    stream_ring.completed=0;pcm_ready=pcm_verified=0;
    pcm_min_ahead=MYY_PCM_POOL-MYY_I2S_N;pcm_underrun=0;
    pcm_producer_max=pcm_producer_calls=pcm_refill_calls=pcm_crc_bad=0;
    prof_producer_wall=prof_producer_irq=0;prof_poll_gap=prof_poll_calls=0;
    wide_fill_max=wide_fill_calls=wide_wait_calls=wide_pump_max=0;wide_fill_low=MYY_PCM_POOL;wide_fill_cycles=wide_pump_cycles=0;
    myy_crc_fast_init(crc_table);myy_crc_shift_init(crc_shift,crc_table);
#if MYY_WAV_PLAYER
    myy_dsp_reset(&audio_dsp);myy_dsp_configure(&audio_dsp,job.rate,dsp_eq_preset,dsp_balance);
#endif
    for(unsigned i=0;i<MYY_PCM_POOL;i++){
#if MYY_WAV_PLAYER
        if(wav_mode&&wav_hires_pipeline&&wav_src.flac&&!wav_eof&&!wav_prefix&&!source_ctl.hold){
            uint64_t left=myy_wav_end(&wav_src)-wav_src.frames;
            unsigned n=left>MYY_I2S_FRAMES?MYY_I2S_FRAMES:(unsigned)left;
            /* Stopped DMA: bounded startup refill for fragmented input. */
            for(unsigned j=0;j<ST_HIRES_LINES&&!myy_wav_hires_ready(&wav_src,n);j++){
                if(!myy_sd_resident_hires_prefetch(wav_src.handle))break;
                hires_prefill++;
                if(!myy_sd_resident_async_drain())break;
            }
        }
#endif
        if(!pcm_fill(i)){stop(true);apll_close();(void)select_stopped(48000u);return false;}
    }
#if MYY_WAV_PLAYER
    if(wav_mode&&wav_hires_pipeline&&wav_src.flac&&wav_src.info.bits==32u&&!wav_eof){
        /* Replenish consumed compressed windows while DMA is still stopped. */
        for(unsigned j=0;j<ST_HIRES_LINES;j++){
            if(!myy_sd_resident_hires_prefetch(wav_src.handle))break;
            if(!myy_sd_resident_async_drain()){stop(true);apll_close();(void)select_stopped(48000u);return false;}
            hires_prefill++;
        }
        bool primed=false;
        if(!myy_sd_resident_async_can_start()||myy_wav_hires_prime(&wav_src,&primed)){stop(true);apll_close();(void)select_stopped(48000u);return false;}
        esp_rom_printf("MYYK FLAC32 ARM MUTED=%u START_PRIME=%u CRC=SLICE8 FRAME_CRC=EAGER_PAIR LIVE_SLICE=1024 REFILL=POOL64_2_3_4MS CRC_PAIR=EXACT_COMBINE HP=%s\n",(unsigned)!wav_prefix,(unsigned)primed,wav_prefix?"ARMING":"OFF");
    }
#endif
    for(unsigned i=0;i<MYY_I2S_N;i++){
        stream_ring.block[i]=i;
        desc[i]=(audio_desc){MYY_I2S_CTRL,(uint32_t)(uintptr_t)stream_buf[i],(uint32_t)(uintptr_t)&desc[(i+1u)%MYY_I2S_N]};
    }
    REG_SET_BIT(DCONF,AHB_DMA_OUT_AUTO_WRBACK_CH0);
    REG_SET_BIT(AHB_DMA_OUT_CONF1_CH0_REG,AHB_DMA_OUT_CHECK_OWNER_CH0);FENCE();
    route(50,IO_MUX_GPIO50_REG,I2S1_O_SD_PAD_OUT_IDX);route(51,IO_MUX_GPIO51_REG,I2S1_O_WS_PAD_OUT_IDX);route(52,IO_MUX_GPIO52_REG,I2S1_O_BCK_PAD_OUT_IDX);
    uint32_t ref;
    if(!ref_now(&ref)||!audio_irq_claim()){stop(true);apll_close();(void)select_stopped(48000u);return false;}
    irq_fault=irq_count=irq_empty=stream_bad=stream_raw=stream_hung=0;
    irq_max_gap=irq_max_cycles=stream_max_pending=0;irq_busy_cycles=0;
    for(unsigned i=0;i<4;i++)myy_audio_trap_stats[i]=0;
    stream_deadline=myy_audio_deadline(job.rate);
    myy_audio_time_init(&stream_time,ref);myy_audio_time_init(&stream_cpu,cyc());
    irq_last=stream_last_progress=cyc();prof_poll_last=irq_last;stream_state=1u;
#if MYY_WAV_PLAYER
    pcm_vq_mode=MYY_NORMAL_PLAYER&&wav_mode&&wav_hires_pipeline&&wav_src.flac&&wav_src.info.bits==32u&&!wav_analog;
    if(pcm_vq_mode)myy_verify_enable(&pcm_vq);
#endif
    REG_WRITE(CLR,0x7f);REG_WRITE(AHB_DMA_OUT_INT_ENA_CH0_REG,AUDIO_MASK);AUDIO_IE=1;FENCE();
    REG_SET_BIT(AHB_DMA_OUT_LINK_CH0_REG,AHB_DMA_OUTLINK_START_CH0);REG_SET_BIT(TX,I2S_TX_START);
    audio_unlock(8u);return true;
}
static void stream_finish(unsigned result,const char *reason){
    if(stream_state!=1u)return;
#if MYY_WAV_PLAYER
#if MYY_WAV_CONTINUOUS
    cross_next.ready=false;
#endif
    if(wav_mode&&wav_analog){
        /* On normal EOF keep a zero-filled ring running for the established
         * DAC soft mute/PDN_DONE shutdown. Faults reset DAC before stop. */
        if((result==2u||result==4u||result==5u)&&!irq_fault){
            if(result==4u)wav_prefix=true; /* no more reads; drain/soft mute */
            uint32_t begin=cyc();bool closed=myy_s31_dac_wav_close();
            source_dac_close_us=(unsigned)((uint32_t)(cyc()-begin)/320u);
            if(!closed){result=3u;reason="DAC_CLOSE";}
            else esp_rom_printf("MYYK SOURCE ANALOG CLOSE RESULT=PASS PDN_DONE=1 HP=OFF ASP=OFF\n");
        }
        else myy_s31_dac_hold_reset();
        wav_analog=false;
    }
    wav_hp_armed=false;
#endif
    (void)audio_lock();
    REG_WRITE(AHB_DMA_OUT_INT_ENA_CH0_REG,0);AUDIO_IE=0;FENCE();
    stream_raw|=REG_READ(RAW);stream_hung|=(REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW)!=0;
    if((result==2u||result==4u||result==5u)&&(irq_fault||stream_bad||stream_hung||(stream_raw&MYY_I2S_ERR_MASK)))result=3u;
    stop(true);REG_CLR_BIT(AHB_DMA_OUT_CONF1_CH0_REG,AHB_DMA_OUT_CHECK_OWNER_CH0);
    audio_irq_release();apll_close();
    /* DMA stopped. Disable the worker before looking at its last result;
     * an owner timeout fails closed, and the next stream must reset safely. */
    bool vq_stopped=pcm_vq_stop();
    if(!vq_stopped){pcm_crc_bad++;stream_bad++;result=3u;reason="PCM_VERIFY_OWNER";}
    unsigned sync_tail=0;
    uint32_t tail=stream_ring.completed-pcm_verified;
    if(tail>MYY_PCM_POOL){pcm_crc_bad++;stream_bad++;tail=0;}
    while(tail--){
        unsigned prechecked=pcm_vq_mode?myy_verify_result(&pcm_vq,pcm_verified):MYY_VERIFY_WAIT;
        if(prechecked==MYY_VERIFY_WAIT)sync_tail++;
        if(prechecked==MYY_VERIFY_BAD||(prechecked==MYY_VERIFY_WAIT&&!pcm_check(pcm_verified))){pcm_crc_bad++;stream_bad++;}
#if MYY_WAV_PLAYER
        else if(wav_mode&&!myy_source_retire(&source_ctl,pcm_verified))stream_bad++;
#endif
        pcm_verified++;
    }
    if((result==2u||result==4u||result==5u)&&(pcm_crc_bad||pcm_underrun||stream_bad||pcm_verified!=stream_ring.completed)){result=3u;reason="PCM_INTEGRITY";}
#if MYY_WAV_PLAYER
    if(wav_mode){
        if(!myy_sd_resident_async_drain()&&(result==2u||result==4u||result==5u)){result=3u;reason="SD_ASYNC";}
        myy_sd_resident_async_report();
        if(wav_hires_pipeline){myy_sd_resident_hires_session_report();myy_wav_hires_end(&wav_src);}
#if MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME
        esp_rom_printf("MYYK NEXT MP3 PRIME REUSED=%u SCOPE=SOURCE FRAME_MATCH=EXACT\n",myy_wav_prime_hits()-next_prime_hits_start);
#endif
        uint64_t retired=source_ctl.retired;
        uint64_t previous=0;uint32_t previous_gen=0;bool crossed=false;
#if MYY_WAV_CONTINUOUS
        if(cross_used){crossed=true;previous=cross_older_frames+cross_previous_frames;previous_gen=cross_previous_gen;}
#endif
        uint64_t current_decoded=wav_src.frames>=source_offset?wav_src.frames-source_offset:0u;
        uint64_t decoded=previous+current_decoded;
        if(result==2u&&(!wav_eof||retired!=previous+myy_wav_end(&wav_src)-source_offset||wav_error)){result=3u;reason="WAV_LENGTH";}
        bool retired_ok=source_ctl.retired_track.generation==source_generation&&retired>=previous&&source_ctl.retired_track.frames==retired-previous;
        #if MYY_WAV_CONTINUOUS
        if(crossed&&result==4u&&source_ctl.retired_track.generation==previous_gen&&
           retired>=cross_older_frames&&retired<=previous&&source_ctl.retired_track.frames==retired-cross_older_frames)retired_ok=true;
#else
        (void)previous_gen;
#endif
        if((result==2u||result==4u||result==5u)&&(source_ctl.account_fault||retired>source_ctl.produced||
           source_ctl.produced!=decoded||source_ctl.produced_track.generation!=source_generation||
           source_ctl.produced_track.frames!=current_decoded||!retired_ok||((result==2u||result==5u)&&retired!=source_ctl.produced))){
            result=3u;reason="SAMPLE_ACCOUNT";
        }
        esp_rom_printf("MYYK SOURCE ACCOUNT DECODED=%u PRODUCED=%u RETIRED=%u HIGH=%u/%u/%u BLOCKS=%u/%u FAULT=%u SCOPE=DMA_CRC_VERIFIED_NOT_WIRE\n",
          (unsigned)decoded,(unsigned)source_ctl.produced,(unsigned)retired,
          (unsigned)(decoded>>32),(unsigned)(source_ctl.produced>>32),(unsigned)(retired>>32),
          (unsigned)source_ctl.published_blocks,(unsigned)source_ctl.retired_blocks,(unsigned)source_ctl.account_fault);
        esp_rom_printf("MYYK SOURCE TRACK GEN=%u PRODUCED_GEN=%u RETIRED_GEN=%u PRODUCED=%u RETIRED=%u HIGH=%u/%u CROSS=%s RESULT=%s\n",
          (unsigned)source_generation,(unsigned)source_ctl.produced_track.generation,(unsigned)source_ctl.retired_track.generation,
          (unsigned)source_ctl.produced_track.frames,(unsigned)source_ctl.retired_track.frames,
          (unsigned)(source_ctl.produced_track.frames>>32),(unsigned)(source_ctl.retired_track.frames>>32),
          crossed?"ON":"OFF",result==2u?"PASS":result==4u?"CANCEL":result==5u?"SKIP":"FAIL");
#if MYY_WAV_CONTINUOUS
        if(crossed)esp_rom_printf("MYYK CROSS %s ACCOUNT PREV=%u CURRENT=%u TOTAL=%u RETIRED=%u RESULT=%s BOUNDARIES=%u SCOPE=DMA_CRC_SESSION\n",
            wav_src.mp3?"MP3":wav_src.flac?"FLAC":"WAV",(unsigned)previous,(unsigned)current_decoded,(unsigned)decoded,(unsigned)retired,result==2u?"PASS":result==4u?"CANCEL":result==5u?"SKIP":"FAIL",(unsigned)cross_boundaries);
#endif
        if(!source_keep_decoder||result!=4u)myy_wav_close(&wav_src);
        if(wav_src.flac&&wav_src.flac_md5_status==3u&&(result==2u||result==4u||result==5u)){result=3u;reason="FLAC_MD5";}
        bool restored=select_stopped(48000u);
        if(!restored)myy_s31_dac_hold_reset();
        if((result==2u||result==4u||result==5u)&&!restored){result=3u;reason="RESTORE_48";}
        /* Full qualification is stricter than a normal source EOF. All checks
         * here execute after DMA and the independent verifier have stopped. */
        bool wide_audit=wav_src.flac&&wav_src.info.bits==32u&&wav_src.info.rate==384000u;
        unsigned core1_checks=atomic_load_explicit(&pcm_vq_core1,memory_order_relaxed);
        unsigned qual=MYQ_UNVERIFIED;
        unsigned audit_faults=0;
        if(wide_audit){
            myy_hires_audit audit={
                .expected=myy_wav_end(&wav_src),.offset=source_offset,
                .decoded=wav_src.frames,.produced=source_ctl.produced,.retired=retired,
                .completed=stream_ring.completed,.verified=pcm_verified,
                .core1=core1_checks,.assist=pcm_vq_help,.tail=sync_tail,
                .crc_equal=wav_data_crc==wav_slot_crc,.crc_bad=pcm_crc_bad,
                .underrun=pcm_underrun,.error=wav_error||stream_bad||irq_fault,
                .owner_ok=pcm_vq_mode&&vq_stopped,.md5=wav_src.flac_md5_status,
                .trailing=wav_src.flac_trailing_bytes,.result=result,
                .rate_ok=stream_time.total<MYY_I2S_REF_HZ/2u||myy_rate_match(wav_pace_hz,stream_rate,20u)
            };
            qual=myy_hires_qualify(&audit,&audit_faults);
            if(qual==MYQ_FAIL&&(result==2u||result==4u||result==5u)){result=3u;reason="HIRES_AUDIT";}
            esp_rom_printf("MYYK SD MUSIC COVERAGE EXPECT=%u/%u OFFSET=%u/%u DECODED=%u/%u PRODUCED=%u/%u RETIRED=%u/%u DMA_BLOCKS=%u CHECKED=%u CORE1=%u ASSIST=%u STOP_TAIL=%u CRC_MATCH=%u FAULT_MASK=%x SCOPE=HI_LO_64BIT\n",
                (unsigned)(audit.expected>>32),(unsigned)audit.expected,(unsigned)(audit.offset>>32),(unsigned)audit.offset,
                (unsigned)(audit.decoded>>32),(unsigned)audit.decoded,(unsigned)(audit.produced>>32),(unsigned)audit.produced,
                (unsigned)(audit.retired>>32),(unsigned)audit.retired,audit.completed,audit.verified,audit.core1,audit.assist,audit.tail,
                (unsigned)audit.crc_equal,audit_faults);
            uint64_t played_ms=retired*1000u/stream_rate;
            uint64_t wall_ms=stream_time.total*1000u/MYY_I2S_REF_HZ;
            unsigned observed_hz=stream_time.total>=MYY_I2S_REF_HZ/2u?(unsigned)((uint64_t)audit.completed*MYY_I2S_FRAMES*MYY_I2S_REF_HZ/stream_time.total):0u;
            esp_rom_printf("MYYK SD MUSIC TIME PLAYED_MS=%u/%u LAST_POLL_MS=%u/%u DMA_HZ_EST=%u MIN_AHEAD=%u SCOPE=RETIRED_MEDIA_HI_LO_64BIT\n",
                (unsigned)(played_ms>>32),(unsigned)played_ms,(unsigned)(wall_ms>>32),(unsigned)wall_ms,observed_hz,(unsigned)pcm_min_ahead);
        }
        esp_rom_printf("MYYK %s RESULT=%s REASON=%s RATE=%u BITS=%u CH=%u FRAMES=%u RETIRED=%u DATA_CRC=%08x SLOT_CRC=%08x CRC_ERR=%u UNDERRUN=%u MIN_AHEAD=%u IRQ_FAULT=%u WAV_ERR=%u RESTORE_48=%u DMA_HZ=%u MAX_POLL_GAP_US=%u MAX_PRODUCER_US=%u WIRE=UNVERIFIED\n",wav_src.mp3?"MP3":wav_src.flac?"FLAC":"WAV",result==2u?"PASS":result==4u?"CANCEL":result==5u?"SKIP":"FAIL",reason,stream_rate,wav_src.info.bits,wav_src.info.channels,(unsigned)wav_src.frames,(unsigned)retired,(unsigned)~wav_data_crc,(unsigned)~wav_slot_crc,(unsigned)pcm_crc_bad,(unsigned)pcm_underrun,(unsigned)pcm_min_ahead,irq_fault,wav_error,(unsigned)restored,wav_pace_hz,(unsigned)(prof_poll_gap/320u),(unsigned)(pcm_producer_max/320u));
        if(wav_src.flac&&wav_src.info.bits==32u)esp_rom_printf("MYYK WIDE REFILL CALLS=%u DECODE_WAIT=%u LOW=%u FILL_AVG_US=%u FILL_MAX_US=%u PUMP_TOTAL_US=%u PUMP_MAX_US=%u\n",wide_fill_calls,wide_wait_calls,wide_fill_low,wide_fill_calls?(unsigned)(wide_fill_cycles/((uint64_t)wide_fill_calls*320u)):0u,wide_fill_max/320u,(unsigned)(wide_pump_cycles/320u),wide_pump_max/320u);
        if(pcm_vq_mode)esp_rom_printf("MYYK WIDE UI RUN=%u DEFER=%u CADENCE_US=5000/8000 SCOPE=ROOT_UI_ONLY\n",wide_ui_runs,wide_ui_defers);
        if(pcm_vq_mode)esp_rom_printf("MYYK PCM VERIFY CORE1=%u CORE0_HELP=%u CACHE=%u WAIT=%u STOP=%s SCOPE=POST_DMA_CRC32\n",atomic_load_explicit(&pcm_vq_core1,memory_order_relaxed),pcm_vq_help,pcm_vq_cached,pcm_vq_wait,vq_stopped?"PASS":"TIMEOUT");
        if(wav_src.info.bits==32u)esp_rom_printf("MYYK FLAC32 LIVE SLICE STEPS=%u MAX_US=%u CRC=SLICE8 FRAME_CRC=EAGER_PAIR CORE1_STRESS=OFF\n",wav_src.flac_wide_steps,wav_src.flac_wide_max_cycles/320u);
        if(wide_audit)esp_rom_printf("MYYK SD MUSIC VERIFY RESULT=%s MD5=%u FRAMES=%u RETIRED=%u CRC_ERR=%u UNDERRUN=%u SCOPE=SD_FILE_PCM_DMA_NOT_WIRE\n",myy_hires_qual_name(qual),wav_src.flac_md5_status,(unsigned)wav_src.frames,(unsigned)retired,(unsigned)pcm_crc_bad,(unsigned)pcm_underrun);
        if(wav_hires_pipeline)esp_rom_printf("MYYK HIRES PIPE RESULT=%s PREFILL=%u SUBMITTED=%u CACHE_WAITS=%u WINDOW_COUNT=%u CACHE_ONLY=1 WIRE=UNVERIFIED\n",result==2u?"EOF":result==4u?"CANCEL":"FAIL",hires_prefill,hires_submits,hires_waits,ST_HIRES_LINES);
        wav_hires_pipeline=false;
        if(wav_src.service){
            const st_service *st=wav_src.service;
            esp_rom_printf("MYYK SOURCE PERF STORAGE_COMMANDS_TOTAL=%u CACHE_HITS_TOTAL=%u CACHE_MISSES_TOTAL=%u SEEK_REUSE_TOTAL=%u PRODUCER_CALLS=%u REFILL_CALLS=%u SCOPE=BOOT_COUNTERS\n",st->commands,st->hits,st->misses,st->seek_reuses,(unsigned)pcm_producer_calls,(unsigned)pcm_refill_calls);
            esp_rom_printf("MYYK SOURCE INPUT PERF WINDOW_HITS=%u WINDOW_FILLS=%u WINDOW_DEMANDS=%u PRIME_READS=%u PRIME_HITS=%u SCOPE=BOOT_COUNTERS\n",st->window_hits,st->window_fills,st->window_demands,st->prime_reads,st->prime_hits);
        }
        if(source_offset)esp_rom_printf("MYYK SOURCE SEGMENT OFFSET=%u CRC_SCOPE=PLAYED_SUFFIX\n",(unsigned)source_offset);
        esp_rom_printf("MYYK SOURCE TIMING OPEN_US=%u CLOSE_US=%u VOLUME_MAX_US=%u ACTIVE_POLL_GAP_US=%u MODE=LIVE_DAC_VOLUME\n",source_dac_open_us,source_dac_close_us,source_dac_volume_max_us,(unsigned)(source_active_poll_gap/320u));
        if(wav_src.flac)esp_rom_printf("MYYK FLAC INTEGRITY FRAME_CRC=REQUIRED MD5=%s BLOCKS=%u MAX_BLOCK=%u MAX_FRAME_US=%u AVG_FRAME_US=%u PLANES=%s\n",wav_src.flac_md5_status==2u?"PASS":wav_src.flac_md5_status==3u?"FAIL":wav_src.flac_md5_status==1u?"INCOMPLETE":wav_src.flac_md5_status==4u?"SKIPPED_SEEK":"ABSENT",wav_src.flac_blocks,wav_src.flac_max_block,(unsigned)(wav_src.flac_max_cycles/320u),wav_src.flac_blocks?(unsigned)(wav_src.flac_total_cycles/((uint64_t)wav_src.flac_blocks*320u)):0u,wav_src.flac_fast?"SRAM":"PSRAM");
        if(wav_src.flac){
            flac_prime_report("FINAL");
            esp_rom_printf("MYYK FLAC PRIME POLICY=EARLY_BANK_FAST_FALLBACK SLICED_STEPS=%u MAX_SLICE_US=%u DEMAND=%u CANCELLED=%u PENDING=%u EXPERIMENTAL_BUDGET=1024\n",wav_src.flac_prime_slices,wav_src.flac_prime_slice_max_cycles/320u,wav_src.flac_prime_demand,wav_src.flac_prime_cancelled,(unsigned)wav_src.flac_prime_pending);
            esp_rom_printf("MYYK FLAC EARLY TRY=%u VERIFIED=%u MISS=%u ERROR=%u DROP=%u STEPS=%u MAX_SLICE_US=%u READY=%u PENDING=%u BUDGET=ADAPTIVE_1024_2048_3072 RETRIES=%u DEMAND_RESUME=%u\n",wav_src.flac_early_attempts,wav_src.flac_early_hits,wav_src.flac_early_misses,wav_src.flac_early_errors,wav_src.flac_early_drops,wav_src.flac_early_steps,wav_src.flac_early_max_cycles/320u,wav_src.flac_early_count,(unsigned)wav_src.flac_early_pending,wav_src.flac_early_retries,wav_src.flac_early_demand);
            if(wav_error||wav_src.flac_trailing_bytes)esp_rom_printf("MYYK FLAC END_DIAG STAGE=%u OFFSET=%u/%u TRAILING=%u/%u DECODED=%u EXPECT=%u MD5=%u\n",wav_src.flac_error_stage,(unsigned)(wav_src.flac_error_at>>32),(unsigned)wav_src.flac_error_at,(unsigned)(wav_src.flac_trailing_bytes>>32),(unsigned)wav_src.flac_trailing_bytes,(unsigned)wav_src.frames,(unsigned)wav_src.info.frames,wav_src.flac_md5_status);
        }
        if(wav_src.flac&&wav_src.flac_pack_slices)esp_rom_printf("MYYK FLAC STAGE PERF PACK_SLICES=%u PACK_MAX_US=%u PACK_AVG_US=%u MD5_SLICES=%u MD5_MAX_US=%u MD5_AVG_US=%u SCOPE=RESIDENT_SLICES CLOCK_ASSUMED_MHZ=320\n",wav_src.flac_pack_slices,wav_src.flac_pack_max/320u,(unsigned)(wav_src.flac_pack_cycles/((uint64_t)wav_src.flac_pack_slices*320u)),wav_src.flac_hash_slices,wav_src.flac_hash_max/320u,wav_src.flac_hash_slices?(unsigned)(wav_src.flac_hash_cycles/((uint64_t)wav_src.flac_hash_slices*320u)):0u);
        if(wav_src.mp3)esp_rom_printf("MYYK MP3 INTEGRITY MPEG_FRAMES=%u GAPLESS=%s SOURCE_CRC=UNAVAILABLE PCM_BITS=24 CACHE_INDEX_HEADERS=%u FULL_INDEX=%u REUSED=%u\n",wav_src.mp3_blocks,wav_src.trim_active?"TRIM_ON":"OFF",wav_src.mp3_cache_headers,(unsigned)wav_src.mp3_indexed,(unsigned)wav_src.mp3_index_reused);
        if(source_keep_decoder&&result!=4u)myy_wav_close(&wav_src);
        if(!MYY_NORMAL_PLAYER&&stream_rate==384000u)myy_thread_audio_end(result,stream_ring.completed);
        source_result=result;wav_mode=false;stream_state=2u;return; /* retain prior suite/normal qualification state */
    }
#endif
    (void)sync_tail;
    bool restored=select_stopped(48000u);if(!restored){myy_s31_dac_hold_reset();result=3u;reason="RESTORE_48";}
    unsigned elapsed_ms=(unsigned)(stream_time.total/16000u);
    unsigned cpu_permille=stream_cpu.total?(unsigned)(irq_busy_cycles*1000u/stream_cpu.total):0;
    unsigned blocks=stream_ring.completed;
    esp_rom_printf("MYYK STREAM RESULT=%s REASON=%s RATE=%u MS=%u BLOCKS=%u BYTES=%u RAW=%08x SRAM_ERR=%u HUNG=%u MAX_PENDING=%u HP=OFF ASP=OFF\n",
        result==2u?"PASS":result==3u?"FAIL":"CANCEL",reason,stream_rate,elapsed_ms,blocks,blocks*MYY_I2S_BYTES,stream_raw,stream_bad,stream_hung,(unsigned)stream_max_pending);
    esp_rom_printf("MYYK AUDIO IRQ COUNT=%u EMPTY=%u FAULT=%u MAX_GAP_CYCLES=%u MAX_ISR_CYCLES=%u ISR_CPU_PERMILLE=%u RESTORE_48=%u\n",
        irq_count,irq_empty,irq_fault,(unsigned)irq_max_gap,(unsigned)irq_max_cycles,cpu_permille,(unsigned)restored);
    uint64_t trap_sum=((uint64_t)myy_audio_trap_stats[2]<<32)|myy_audio_trap_stats[1];
    esp_rom_printf("MYYK IRQ TRAP PROFILE COUNT=%u MAX_CYCLES=%u PM=%u BODY_PM=%u FRAME_BYTES=288 SCOPE=ENTRY_TO_FP_RESTORE_EXCLUDES_TAIL\n",
        (unsigned)myy_audio_trap_stats[0],(unsigned)myy_audio_trap_stats[3],myy_profile_permille(trap_sum,stream_cpu.total),cpu_permille);
    esp_rom_printf("MYYK PCM POOL BLOCKS=%u VERIFIED=%u CRC_ERR=%u UNDERRUN=%u MIN_AHEAD=%u PRODUCER_CALLS=%u MAX_PRODUCER_CYCLES=%u WIRE=UNVERIFIED\n",
        (unsigned)MYY_PCM_POOL,(unsigned)pcm_verified,(unsigned)pcm_crc_bad,(unsigned)pcm_underrun,(unsigned)pcm_min_ahead,(unsigned)pcm_producer_calls,(unsigned)pcm_producer_max);
    /* Exclusive here subtracts only measured IRQ body, not trap entry/exit.
     * No init/stop/tail verification or decoder included. */
    uint64_t producer_net=myy_profile_exclusive(prof_producer_wall,prof_producer_irq);
    esp_rom_printf("MYYK AUDIO PROFILE RATE=%u POLLS=%u ACTIVE_POLL_MAX_GAP=%u PRODUCER_WALL_PM=%u PRODUCER_NET_PM=%u ISR_PM=%u MEASURED_COMBINED_PM=%u SCOPE=PRODUCER_AND_ISR_ONLY\n",
        stream_rate,(unsigned)prof_poll_calls,(unsigned)prof_poll_gap,myy_profile_permille(prof_producer_wall,stream_cpu.total),myy_profile_permille(producer_net,stream_cpu.total),cpu_permille,myy_profile_permille(producer_net+irq_busy_cycles,stream_cpu.total));
    if(stream_rate==384000u)myy_thread_audio_end(result,stream_ring.completed);
    if(result==2u){stream_pass_mask|=1u<<stream_case;stream_case++;
        if(stream_case<MYY_AUDIO_CASES){myy_rwdt_feed();if(stream_begin_case())return;result=3u;esp_rom_printf("MYYK AUDIO CASE START FAIL index=%u\n",stream_case);}
    }
    stream_state=result;
    esp_rom_printf("MYYK AUDIO SUITE RESULT=%s PASS_MASK=%x EXPECT=%x\n",result==2u?"PASS":result==3u?"FAIL":"CANCEL",stream_pass_mask,(1u<<(unsigned)MYY_AUDIO_CASES)-1u);
}
void myy_s31_stream_cancel(void){
#if MYY_WAV_PLAYER
    if(source_seek_pending){source_seek_pending=false;myy_wav_close(&wav_src);source_result=4u;source_offset=0;esp_rom_printf("MYYK SOURCE SEEK RESULT=CANCEL\n");return;}
#endif
    stream_finish(4u,"REQUEST");
#if MYY_WAV_PLAYER && MYY_WAV_CONTINUOUS
    /* Explicit user stop/switch takes priority over an unannounced boundary
     * that may have drained while the DAC was closing. */
    cross_notice=false;
#endif
}
bool myy_s31_stream_start(void){
    if(stream_state==1u)return false;
    stream_case=stream_pass_mask=0;stream_state=0;
    if(stream_begin_case())return true;
    stream_state=3u;esp_rom_printf("MYYK AUDIO SUITE START FAIL\n");return false;
}
void myy_s31_stream_poll(void){
    if(stream_state!=1u)return;
    uint32_t at=cyc(),gap=at-prof_poll_last;prof_poll_last=at;prof_poll_calls++;
    if(gap>prof_poll_gap)prof_poll_gap=gap;
#if MYY_WAV_PLAYER
    if(wav_mode){if(!source_exclude_gap&&gap>source_active_poll_gap)source_active_poll_gap=gap;source_exclude_gap=false;}
#endif
    if(!MYY_PCM_INJECT_STARVE)pcm_produce();
    uint32_t now,cycle=cyc();myy_audio_time_step(&stream_cpu,cycle);
    if(!ref_now(&now)){stream_finish(3u,"TIMER");return;}
    myy_audio_time_step(&stream_time,now);
#if MYY_WAV_PLAYER && MYY_HIRES_FLAC_PRIME
    /* Serial is synchronous. Only report active low-rate FLAC with a full
     * queue and ample reserve, once per five seconds; high rates report at stop. */
    if(wav_mode&&wav_src.flac&&stream_rate<=48000u&&!wav_prefix&&!wav_eof&&!source_ctl.hold&&!source_ctl.paused&&!irq_fault&&
       stream_time.total>=flac_prime_report_at&&myy_ahead_reserve_us(stream_rate,pcm_ready-stream_ring.completed)>=100000u){
        flac_prime_report_at=stream_time.total+5ull*MYY_I2S_REF_HZ;
        flac_prime_report("LIVE");
    }
#endif
    /* Snapshot with interrupts briefly masked; never hold mask across I2C or logs. */
    uint32_t s=audio_lock(),progress=stream_last_progress,blocks=stream_ring.completed,count=irq_count,fault=irq_fault;
    uint32_t raw=REG_READ(RAW),hung=REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW;
    uint32_t current=cyc();audio_unlock(s);
    if(fault||(raw&MYY_I2S_ERR_MASK)||hung){
#if MYY_WAV_PLAYER
        if(fault==9u&&wav_mode&&wav_error&&!(raw&MYY_I2S_ERR_MASK)&&!hung){stream_finish(3u,"SOURCE_DECODE");return;}
#endif
        stream_finish(3u,fault==7u?"PCM_UNDERRUN":fault==5u?"PCM_INTEGRITY":"IRQ_OR_DMA_HW");return;
    }
    if((uint32_t)(current-progress)>stream_deadline){stream_finish(3u,"NO_IRQ_WRITEBACK");return;}
#if MYY_WAV_PLAYER
    if(wav_mode){
        if(wav_eof&&blocks>=wav_end_block){
            /* For short clips the block quantization dominates. Longer clips
             * must match measured DMA retirement cadence within 2%. */
            if(stream_time.total>=MYY_I2S_REF_HZ/2u){
                wav_pace_hz=(unsigned)((uint64_t)blocks*MYY_I2S_FRAMES*MYY_I2S_REF_HZ/stream_time.total);
                if(!myy_rate_match(wav_pace_hz,stream_rate,20u)){stream_finish(3u,"WAV_PACE");return;}
            }
            stream_finish(source_tail_rejected?5u:2u,source_tail_rejected?"FLAC_TAIL_FORMAT":wav_src.flac_trailing_bytes?"EOF_TRAILING_DATA":"EOF");
        }
        return;
    }
#endif
    uint64_t target=(uint64_t)stream_seconds*MYY_I2S_REF_HZ;
    if(stream_cpu.total>(uint64_t)(stream_seconds+1u)*MYY_AUDIO_CPU_HZ){stream_finish(3u,"TIMEBASE");return;}
    if(stream_time.total>=target){
        bool ok=ref_ready()&&count&&myy_audio_pace(stream_rate,stream_seconds,stream_time.total,blocks);
        stream_finish(ok?2u:3u,ok?"DURATION":"PACE");
    }
}

#if MYY_WAV_PLAYER
/* Core0 only. Called with DMA live and zero-fill prefix/EOF, never from ISR.
 * Clock checks use retired DMA blocks (wire/analog measurements still absent). */
bool myy_s31_wav_clock_check(unsigned ms){
    if(!wav_mode||stream_state!=1u||(!wav_prefix&&!wav_eof&&!source_ctl.hold))return false;
    uint32_t t=cyc(),first=stream_ring.completed;
    uint32_t limit=ms*320000u;
    do{
        pcm_produce();myy_rwdt_feed();
        /* Complete only the already-owned SD request while the silence ring
         * clocks the DAC. Do not submit or wait for a new transfer here.
         * A storage failure stays latched; stream_finish drains/checks it
         * after the DAC's mute/PDN sequence, never bypassing safe shutdown. */
        (void)myy_sd_resident_async_poll();
        if(irq_fault||(REG_READ(RAW)&MYY_I2S_ERR_MASK)||
            (REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW)||
            (uint32_t)(cyc()-stream_last_progress)>stream_deadline)return false;
    }while((uint32_t)(cyc()-t)<limit);
    return ms<12u||stream_ring.completed!=first;
}
/* Live volume control only: no decoding or waits inside I2C transactions.
 * Foreground admits the transaction with a prefilled ring; the IRQ continues
 * to retire descriptors. Preserve the stricter silence-only open/close guard. */
bool myy_s31_wav_live_clock_ok(void){
    return wav_mode&&wav_analog&&stream_state==1u&&!irq_fault&&
        !(REG_READ(RAW)&MYY_I2S_ERR_MASK)&&
        !(REG_READ(I2S_INT_RAW_REG(1))&I2S_TX_HUNG_INT_RAW)&&
        (uint32_t)(cyc()-stream_last_progress)<=stream_deadline;
}
bool myy_s31_wav_active(void){return wav_mode&&stream_state==1u;}
bool myy_s31_source_ahead_ready(void){
    if(wav_hires_pipeline||!myy_sd_resident_async_can_start()||!myy_s31_wav_active()||!wav_src.live||wav_prefix||wav_eof||source_ctl.hold||source_ctl.paused||irq_fault||stream_rate>384000u)return false;
    uint32_t done=stream_ring.completed;FENCE();
    uint32_t ahead=pcm_ready-done;
    return myy_sd_resident_async_admit(ahead,stream_rate);
}
void myy_s31_source_ahead(const fs_entry *next){
    if(!myy_s31_source_ahead_ready())return;
    uint64_t next_offset=0;
#if MYY_WAV_CONTINUOUS
    if(cross_notice)next=0; /* UI still names previous track; only current-file refill is safe. */
#endif
#if MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME
    /* At most every 250 ms, only at full producer reserve. */
    uint32_t now=cyc(),done=stream_ring.completed;FENCE();
    uint32_t queued=pcm_ready-done;
    if(stream_rate<=48000u&&queued==MYY_PCM_POOL&&(uint32_t)(now-next_prime_last)>=80000000u
#if MYY_WAV_CONTINUOUS
       &&!cross_notice
#endif
       ){
        next_prime_last=now;
        unsigned result=myy_wav_prime_next_mp3(wav_src.service,next);
        if(result==1u){
            unsigned rate=0,ch=0,frames=0;
            bool spec=myy_wav_prime_spec(wav_src.service,next,&rate,&ch,&frames);
            esp_rom_printf("MYYK NEXT MP3 PRIME RESULT=PASS FRAMES=%u MPEG_FRAMES=%u US=%u CACHE_ONLY=1 RATE=%u CH=%u SAME_SPEC=%u CROSS=OFF\n",myy_wav_prime_count()*1152u,myy_wav_prime_count(),(unsigned)((uint32_t)(cyc()-now)/320u),rate,ch,(unsigned)(spec&&rate==stream_rate&&ch==wav_src.info.channels&&wav_src.info.bits==24u));
            return;
        }
    }
    if(!myy_s31_source_ahead_ready())return;
    (void)myy_wav_prime_need(wav_src.service,next,&next_offset);
#if MYY_MP3_CONTINUOUS && MYY_MP3_GAPLESS_TRIM
    (void)myy_mp3_successor_need(&wav_src,next,&next_offset);
#endif
#endif
#if MYY_FLAC_CONTINUOUS
    (void)myy_flac_successor_need(&wav_src,next,&next_offset);
#endif
    myy_sd_resident_async_prefetch(wav_src.handle,stream_rate>48000u?0:next,next_offset);
}
void myy_s31_source_ahead_fault(void){if(myy_s31_wav_active())stream_finish(3u,"SD_ASYNC");}
unsigned myy_s31_source_level_now(void){return source_ctl.volume;}
bool myy_s31_source_analog_active(void){return myy_s31_wav_active()&&wav_analog;}
/* UI only posts a request. DAC transactions and logs run at the root. */
void myy_s31_source_pause(void){
    if((!myy_s31_wav_active()&&!source_seek_pending)||wav_eof)return;
    source_ctl.paused=!source_ctl.paused;
    myy_source_hold(&source_ctl,source_seek_pending?0u:pcm_ready,wav_analog);
    if(!source_ctl.paused){source_ctl.announced=false;wav_resume_pending=true;}
    else wav_resume_pending=false;
}
void myy_s31_source_set_level(unsigned v){
    if((!myy_s31_source_analog_active()&&!(source_seek_pending&&wav_prefix))||wav_eof)return;
    source_ctl.volume=myy_source_level(v);
}
void myy_s31_source_control_poll(void){
    if(source_seek_pending){
#if MYY_MP3_PLAYER && MYY_NORMAL_PLAYER
        if(wav_src.mp3_open_pending){
            uint32_t begin=cyc();wav_error=myy_wav_open_step(&wav_src);myy_rwdt_feed();
            unsigned us=(uint32_t)(cyc()-begin)/320u;source_open_slices++;
            if(us>source_open_max_us)source_open_max_us=us;
            if(wav_error){source_seek_pending=false;(void)source_open_reject(&source_open_entry,wav_src.service);return;}
            if(wav_src.mp3_open_pending)return;
            source_seek_pending=false;
            esp_rom_printf("MYYK MP3 OPEN INDEX READY HEADERS=%u READS=%u SLICES=%u MAX_SLICE_US=%u COUNT=%s\n",wav_src.mp3_index_headers,wav_src.mp3_index_reads,source_open_slices,source_open_max_us,wav_src.trim_count_verified?"VERIFIED":"UNVERIFIED");
            (void)source_start_finish(&source_open_entry,source_seek_permille,source_ctl.paused,source_ctl.volume);return;
        }
#endif
        if(wav_src.mp3_indexing){
            uint32_t index_at=cyc();
            wav_error=myy_wav_seek_index(&wav_src,source_seek_permille,&source_offset);myy_rwdt_feed();
            unsigned index_us=(uint32_t)(cyc()-index_at)/320u;
            source_index_slices++;source_index_total_us+=index_us;
            if(index_us>source_index_max_us)source_index_max_us=index_us;
            if(wav_error){source_seek_pending=false;myy_wav_close(&wav_src);source_result=3u;esp_rom_printf("MYYK SOURCE SEEK INDEX RESULT=FAIL ERR=%u\n",wav_error);return;}
            if(wav_src.mp3_indexing)return;
            esp_rom_printf("MYYK MP3 INDEX READY HEADERS=%u READS=%u TARGET=%u SLICES=%u MAX_SLICE_US=%u SCAN_US=%u DURATION=%s SCOPE=LATEST_REQUEST_INDEX COUNTS=SOURCE_TOTAL\n",wav_src.mp3_index_headers,wav_src.mp3_index_reads,(unsigned)source_offset,source_index_slices,source_index_max_us,(unsigned)source_index_total_us,wav_src.mp3_indexed?"EXACT":"ESTIMATED");
        }
        /* Yield at a resumable FLAC slice boundary, or the existing MP3 frame boundary. */
        uint32_t begin=cyc();
        for(unsigned i=0;i<16u&&wav_src.frames<source_offset;i++){
            uint64_t before=wav_src.frames;
            wav_error=myy_wav_discard_frame_step(&wav_src,source_offset,wav_raw);source_seek_steps++;
            myy_rwdt_feed();
            if(wav_error||wav_src.frames<before||(wav_src.frames==before&&!wav_src.flac_slice_pending)||wav_src.frames>source_offset){source_seek_pending=false;myy_wav_close(&wav_src);source_result=3u;esp_rom_printf("MYYK SOURCE SEEK RESULT=FAIL ERR=%u\n",wav_error);return;}
            if((uint32_t)(cyc()-begin)>=2560000u)break;
        }
        if(wav_src.frames==source_offset){source_seek_pending=false;esp_rom_printf("MYYK SOURCE SEEK PREROLL_DONE OFFSET=%u STEPS=%u\n",(unsigned)source_offset,source_seek_steps);if(wav_src.flac)esp_rom_printf("MYYK FLAC SEEK SLICES=%u MAX_SLICE_US=%u BUDGET_SAMPLES=ADAPTIVE_256_512\n",wav_src.flac_slice_steps,wav_src.flac_slice_max_cycles/320u);(void)source_launch();}
        return;
    }
    if(!myy_s31_wav_active()||wav_eof||irq_fault)return;
    if(wav_resume_pending&&!source_ctl.hold){wav_resume_pending=false;esp_rom_printf("MYYK SOURCE RESUME RESULT=PASS PRODUCED=%u\n",(unsigned)wav_src.frames);}
    uint32_t done=stream_ring.completed;FENCE();
    if(wav_analog&&source_ctl.volume!=source_ctl.applied&&
       myy_source_volume_ready(pcm_ready,done,stream_rate)){
        uint32_t begin=cyc();bool changed=myy_s31_dac_source_volume(source_ctl.volume);
        unsigned us=(unsigned)((uint32_t)(cyc()-begin)/320u);if(us>source_dac_volume_max_us)source_dac_volume_max_us=us;
        if(!changed){stream_finish(3u,"DAC_VOLUME");return;}
        source_ctl.applied=source_ctl.volume;
        esp_rom_printf("MYYK SOURCE VOLUME LEVEL=%u ATTEN_CODE=%02x RESULT=PASS MODE=LIVE_RAMP US=%u HOLD=%u\n",source_ctl.applied,myy_tone_volume(source_ctl.applied),us,(unsigned)source_ctl.hold);
    }
    /* Speculative index work is only admitted when PCM is nearly full.
     * The storage helper cannot launch a physical read or move the live file. */
    done=stream_ring.completed;FENCE();
    if(!source_ctl.paused&&!source_ctl.hold&&(uint32_t)(pcm_ready-done)>=MYY_PCM_POOL-2u&&(uint32_t)(pcm_ready-done)<=MYY_PCM_POOL&&
       myy_wav_index_cached(&wav_src)){
        esp_rom_printf("MYYK MP3 CACHE INDEX READY HEADERS=%u DURATION=EXACT\n",wav_src.mp3_cache_headers);
    }
    if(source_ctl.paused&&!source_ctl.announced&&myy_source_drained(&source_ctl,stream_ring.completed)){
        source_ctl.announced=true;
        esp_rom_printf("MYYK SOURCE PAUSE RESULT=PASS PRODUCED=%u BOUNDARY=%u\n",(unsigned)wav_src.frames,(unsigned)source_ctl.boundary);
    }
}

/* Core0 foreground only. Shorten idle delay for any low-reserve source.
 * Preserve UI dispatch every root iteration; no changes to the ISR. */
unsigned myy_s31_wav_idle_cap(void){
    if(source_seek_pending)return 100u;
    if(!myy_s31_wav_active())return 0;
    if(!wav_eof){uint32_t done=stream_ring.completed;FENCE();
        if(wav_hires_pipeline&&wav_src.flac&&wav_src.info.bits==32u&&!source_ctl.hold&&
           (wav_src.flac_wide_pending||pcm_ready-done<MYY_PCM_POOL))return 25u;
        return myy_pcm_idle_us(stream_rate,pcm_ready-done);
    }
    return 500u;
}
unsigned myy_s31_source_result(void){return source_result;}
bool myy_s31_source_paused(void){return (myy_s31_wav_active()||source_seek_pending)&&source_ctl.paused;}
bool myy_s31_source_seeking(void){return source_seek_pending;}
bool myy_s31_source_normal_ready(void){
    if(stream_state!=0u||!ref_ready())return false;
    stream_state=2u; /* normal mode: readiness only, not full-suite PASS */
    return true;
}
static void source_reset_for_seek(unsigned pos,bool paused,unsigned level){
#if MYY_WAV_CONTINUOUS
    cross_reset();
#endif
    wav_mode=false;wav_prefix=false;wav_analog=false;wav_hp_armed=false;wav_eof=false;wav_resume_pending=false;wav_end_block=0;source_tail_rejected=false;
    myy_source_init(&source_ctl);
    source_generation=myy_track_next(source_generation);
    (void)myy_source_seed_track(&source_ctl,source_generation);
    source_ctl.volume=myy_source_level(level);source_ctl.paused=paused;myy_source_hold(&source_ctl,0,false);
    /* End of slider maps to last valid frame, never an empty stream. */
    if(pos>1000u)pos=1000u;
    source_offset=myy_wav_target(&wav_src,pos);
    source_seek_steps=0;source_seek_permille=pos;
    source_index_slices=source_index_max_us=0;source_index_total_us=0;
    wav_src.flac_slice_steps=wav_src.flac_slice_max_cycles=0;
}
static bool source_open_reject(const fs_entry *selected,st_service *st){
        /* Only a file-local parse rejection may be skipped. I/O and decoder
         * hardware self-check failures must stop rather than cycle tracks. */
        bool skip=selected&&st->online&&(wav_error==WAV_FORMAT||wav_error==WAV_UNSUPPORTED);
        esp_rom_printf("MYYK SOURCE OPEN RESULT=%s ERR=%u MODE=%s\n",skip?"SKIP":"FAIL",wav_error,selected?"LIBRARY":"MARKER");source_result=skip?5u:3u;return false;
}
static bool source_start_finish(const fs_entry *selected,unsigned pos,bool paused,unsigned level){
    if(sd_test_request&&(!wav_src.flac||wav_src.info.bits!=32u||wav_src.info.rate!=384000u||wav_src.info.channels!=2u)){
        esp_rom_printf("MYYK SD MUSIC TEST RESULT=REJECT REASON=EXPECTED_FLAC_32_384_STEREO\n");
        myy_wav_close(&wav_src);source_result=3u;return false;
    }
    if(wav_src.info.bits==32u&&!MYY_SOURCE_ANALOG_HIGH&&!source_wide_muted()){
        esp_rom_printf("MYYK SOURCE OPEN RESULT=SKIP REASON=PCM32_MUTED_QUAL_OR_PROFILE_UNAVAILABLE\n");
        myy_wav_close(&wav_src);source_result=selected?5u:3u;return false;
    }
#if MYY_NORMAL_PLAYER
    extern bool myy_s31_normal_rate_ok(unsigned);
    if(!myy_s31_normal_rate_ok((unsigned)wav_src.info.rate)){
        esp_rom_printf("MYYK SOURCE OPEN RESULT=%s REASON=RATE_NOT_QUALIFIED RATE=%u\n",selected?"SKIP":"FAIL",(unsigned)wav_src.info.rate);
        myy_wav_close(&wav_src);source_result=selected?5u:3u;return false;
    }
    /* Listening mode must not silently advance a digital-only track. */
    if(selected&&MYY_SOURCE_ANALOG&&!source_wide_muted()&&!myy_source_analog_allowed((unsigned)wav_src.info.rate,MYY_SOURCE_ANALOG,MYY_SOURCE_ANALOG_HIGH,MYY_WAV_ANALOG,!wav_src.flac&&!wav_src.mp3)){
        esp_rom_printf("MYYK SOURCE OPEN RESULT=SKIP REASON=ANALOG_RATE_NOT_AUTHORIZED RATE=%u\n",(unsigned)wav_src.info.rate);
        myy_wav_close(&wav_src);source_result=5u;return false;
    }
    /* After a protected shutdown, only a subsequent explicit start can
     * reach this point (hardware faults never trigger auto-advance). */
    if(!myy_s31_dac_is_ready()){
        bool recovered=ref_ready()&&i2s_tx_stopped()&&myy_s31_dac_prepare();
        esp_rom_printf("MYYK SOURCE DAC REARM RESULT=%s MODE=STOPPED_SAFE_INIT\n",recovered?"PASS":"FAIL");
        if(!recovered){myy_wav_close(&wav_src);source_result=3u;return false;}
    }
#endif
    if(wav_src.mp3)esp_rom_printf("MYYK MP3 PREFLIGHT RESULT=PASS HEADERS=%u READS=%u WINDOW=16384 MODE=%s DURATION=%s INDEX_HEADERS=%u INDEX_READS=%u REUSED=%u\n",wav_src.mp3_scan_headers,wav_src.mp3_scan_reads,wav_src.mp3_fast?"PREFIX":"FULL_SCAN",wav_src.mp3_estimated?"ESTIMATED":"EXACT",wav_src.mp3_index_headers,wav_src.mp3_index_reads,(unsigned)wav_src.mp3_index_reused);
    if(wav_src.mp3)esp_rom_printf("MYYK MP3 GAPLESS META=%s XING_FRAMES=%u DELAY=%u PADDING=%u TRIM=%s COUNT=%s BEGIN=%u END=%u\n",wav_src.mp3_gapless_count?"LAME_HINT":"ABSENT_OR_UNSUPPORTED",wav_src.mp3_gapless_count,wav_src.mp3_gapless_delay,wav_src.mp3_gapless_padding,wav_src.trim_active?"ON":"OFF",wav_src.trim_count_verified?"VERIFIED":"UNVERIFIED",
         (unsigned)myy_wav_begin(&wav_src),(unsigned)myy_wav_end(&wav_src));
    if(wav_src.info.rate>48000u){
        unsigned rate=(unsigned)wav_src.info.rate;
        esp_rom_printf("MYYK HIRES RATE=%u SLOT_BPS=%u FULL_RESERVE_US=%u IDLE_CAP_US=%u WIRE=UNVERIFIED\n",
            rate,rate*8u,(unsigned)((MYY_PCM_POOL-MYY_I2S_N-1u)*MYY_I2S_FRAMES*1000000ull/rate),
            myy_pcm_idle_us(rate,MYY_PCM_POOL));
    }
    source_reset_for_seek(pos,paused,level);
    wav_prefix=(wav_src.info.bits!=32u||MYY_SOURCE_ANALOG_HIGH)&&myy_source_analog_allowed((unsigned)wav_src.info.rate,MYY_SOURCE_ANALOG,MYY_SOURCE_ANALOG_HIGH,MYY_WAV_ANALOG,!wav_src.flac&&!wav_src.mp3);
    esp_rom_printf("MYYK %s START NAME=%s RATE=%u BITS=%u CH=%u FRAMES=%u ANALOG_REQUEST=%u MODE=SOURCE_PCM\n",wav_src.mp3?"MP3":wav_src.flac?"FLAC":wav_src.dsd?"DSD":wav_src.info.big_endian?"AIFF":"WAV",selected?selected->name:wav_src.mp3?"MYYPLAY.MP3":wav_src.flac?"MYYPLAY.FLAC":"MYYPLAY.WAV",(unsigned)wav_src.info.rate,(unsigned)wav_src.info.bits,(unsigned)wav_src.info.channels,(unsigned)wav_src.info.frames,(unsigned)wav_prefix);
    esp_rom_printf("MYYK SOURCE OUTPUT REQUEST=%s REASON=%s RATE=%u WIRE=UNVERIFIED\n",wav_prefix?"ANALOG":"DIGITAL_ONLY",wav_prefix?"GUARDED_LOW_VOLUME":wav_src.info.bits==32u?"PCM32_MUTED_DIAGNOSTIC":MYY_SOURCE_ANALOG?"RATE_NOT_AUTHORIZED":"ANALOG_DISABLED",(unsigned)wav_src.info.rate);
    if(wav_src.flac&&wav_src.info.bits==32u&&wav_src.info.rate==384000u){
        uint64_t expected=myy_wav_end(&wav_src);
        esp_rom_printf("MYYK SD MUSIC TARGET FRAMES=%u/%u SECONDS=%u OFFSET=%u/%u MD5_PRESENT=%u OUTPUT=MUTED_ONLY WAIT_FOR_EOF=1\n",
            (unsigned)(expected>>32),(unsigned)expected,(unsigned)(expected/384000u),(unsigned)(source_offset>>32),(unsigned)source_offset,
            (unsigned)(wav_src.flac_md5_status==1u));
    }
    if(source_offset){
        esp_rom_printf("MYYK SOURCE SEEK TARGET=%u MODE=%s\n",(unsigned)source_offset,(wav_src.flac||wav_src.mp3)?"PREROLL":"PCM_DIRECT");
        if(wav_src.flac||wav_src.mp3){
            uint32_t index_begin=cyc();wav_error=myy_wav_seek_index(&wav_src,pos,&source_offset);
            unsigned index_us=(uint32_t)(cyc()-index_begin)/320u;
            if(wav_src.mp3&&wav_src.mp3_indexing){source_index_slices=1u;source_index_total_us=index_us;source_index_max_us=index_us;}
            if(wav_error){myy_wav_close(&wav_src);source_result=3u;esp_rom_printf("MYYK SOURCE SEEK INDEX RESULT=FAIL ERR=%u\n",wav_error);return false;}
            esp_rom_printf("MYYK SOURCE SEEK INDEX FROM=%u TARGET=%u MP3_INDEX=%u FLAC_TABLE=%u INDEX_PENDING=%u CACHE_HEADERS=%u INDEX_CPU_US=%u DURATION=%s\n",(unsigned)wav_src.frames,(unsigned)source_offset,(unsigned)wav_src.mp3_indexed,(unsigned)wav_src.flac_indexed,(unsigned)wav_src.mp3_indexing,wav_src.mp3_cache_headers,index_us,wav_src.mp3&&!wav_src.mp3_indexed?"ESTIMATED":"EXACT");
            if(!wav_src.mp3_indexing&&wav_src.frames==source_offset)return source_launch();
            source_seek_pending=true;return true;
        }
        wav_error=myy_wav_seek_pcm(&wav_src,source_offset);
        if(wav_error){myy_wav_close(&wav_src);source_result=3u;esp_rom_printf("MYYK SOURCE SEEK RESULT=FAIL ERR=%u\n",wav_error);return false;}
    }
    return source_launch();
}
static bool source_start_at(const fs_entry *selected,unsigned pos,bool paused,unsigned level){
    source_result=3u; /* every rejected start must replace the previous result */
    if(stream_state!=2u||wav_mode||irq_owned||source_seek_pending){esp_rom_printf("MYYK SOURCE START REJECT REASON=STATE STATE=%u IRQ_OWNED=%u\n",stream_state,(unsigned)irq_owned);return false;}
    st_service *st=myy_sd_resident_service();if(!st){esp_rom_printf("MYYK SOURCE START REJECT REASON=STORAGE_OFFLINE\n");return false;}
    source_result=0;
    uint32_t file_begin=cyc();
#if MYY_MP3_PLAYER && MYY_NORMAL_PLAYER
    wav_error=selected?myy_wav_open_entry_deferred(&wav_src,st,selected):myy_wav_open(&wav_src,st);
#else
    wav_error=selected?myy_wav_open_entry(&wav_src,st,selected):myy_wav_open(&wav_src,st);
#endif
    esp_rom_printf("MYYK SOURCE FILE_OPEN_US=%u RESULT=%s INDEX_PENDING=%u " MYY_RELEASE_STAMP "\n",(unsigned)((uint32_t)(cyc()-file_begin)/320u),wav_error?"FAIL":"PASS",(unsigned)wav_src.mp3_open_pending);
    if(wav_error)return source_open_reject(selected,st);
#if MYY_MP3_PLAYER && MYY_NORMAL_PLAYER
    if(wav_src.mp3_open_pending){
        source_open_entry=*selected;source_open_slices=source_open_max_us=0;
        myy_source_init(&source_ctl);source_ctl.paused=paused;source_ctl.volume=myy_source_level(level);
        source_seek_permille=pos;source_offset=0;wav_eof=false;wav_analog=false;wav_resume_pending=false;
        wav_prefix=(wav_src.info.bits!=32u||MYY_SOURCE_ANALOG_HIGH)&&myy_source_analog_allowed((unsigned)wav_src.info.rate,MYY_SOURCE_ANALOG,MYY_SOURCE_ANALOG_HIGH,MYY_WAV_ANALOG,false);
        source_seek_pending=true;return true;
    }
#endif
    return source_start_finish(selected,pos,paused,level);
}

static bool source_launch(void){
#if MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME
    next_prime_hits_start=myy_wav_prime_hits();next_prime_last=cyc();
#endif
    wav_mode=true;
    flac_prime_report_at=5ull*MYY_I2S_REF_HZ;
    wav_src.hires_cache_only=wav_hires_pipeline=false;hires_prefill=hires_submits=hires_waits=0;
    /* Recheck after seek/preroll, before touching the live DMA ring. */
    if(wav_src.info.bits==32u&&!MYY_SOURCE_ANALOG_HIGH&&!source_wide_muted()){
        esp_rom_printf("MYYK SOURCE START REJECT REASON=PCM32_MUTED_GATE_LOST\n");
        myy_wav_close(&wav_src);wav_mode=false;source_result=3u;return false;
    }
    bool flac_hires=myy_wav_hires_flac_supported(&wav_src);
    if(wav_src.flac&&wav_src.info.rate>=88200u){
        esp_rom_printf("MYYK HIRES FLAC PROFILE=%s MAX_BLOCK=%u MAX_COMPRESSED=%u WIRE=UNVERIFIED\n",flac_hires?(wav_src.flac_max_block<=1024u?"RESIDENT_SMALL_FRAME":"RESIDENT_EXTENDED_FRAME"):wav_src.info.rate>192000u?"REJECT":"LEGACY",wav_src.flac_max_block,MYY_HIRES_FLAC_FRAME_MAX);
        if(!flac_hires&&wav_src.info.rate>192000u){myy_wav_close(&wav_src);wav_mode=false;source_result=3u;return false;}
    }
    if(flac_hires||(!wav_src.flac&&!wav_src.mp3&&!wav_src.dsd&&(wav_src.info.rate==352800u||wav_src.info.rate==384000u))){
        myy_sd_resident_hires_session_begin();
        /* DMA is stopped. Prefill compressed/raw input before starting the
         * existing SRAM PCM pool. No analog protection is changed. */
        uint32_t map_begin=cyc();fs_result map_result=FS_UNSUPPORTED;
        if(myy_sd_resident_async_can_start())map_result=st_hires_prepare(wav_src.service,wav_src.handle);
        esp_rom_printf("MYYK HIRES MAP RESULT=%u RUNS=%u MODE=%s US=%u\n",(unsigned)map_result,wav_src.service->hires_runs,map_result?"UNAVAILABLE":wav_src.service->hires_runs?"FAT_RUNS":"CONTIGUOUS",(unsigned)((uint32_t)(cyc()-map_begin)/320u));
        if(map_result==FS_OK&&myy_wav_hires_begin(&wav_src)){
            wav_hires_pipeline=true;
            bool prefill_ok=true;
            for(unsigned i=0;i<ST_HIRES_LINES;i++){
                if(!myy_sd_resident_hires_prefetch(wav_src.handle))break;
                if(!myy_sd_resident_async_drain()){prefill_ok=false;break;}
                hires_prefill++; /* Count only completed, verified cache fills. */
            }
            /* No plan is normal at EOF or when all windows are resident.
             * A failed submit/drain must never be interpreted as cache full. */
            prefill_ok=prefill_ok&&wav_src.service->online&&myy_sd_resident_async_can_start();
            if(wav_src.info.bits==32u)prefill_ok=prefill_ok&&myy_sd_resident_flac32_ready();
            esp_rom_printf("MYYK HIRES PREFILL RESULT=%s COMPLETED=%u DMA_STARTED=0\n",prefill_ok?"PASS":"FAIL",hires_prefill);
            if(!prefill_ok){myy_wav_close(&wav_src);wav_hires_pipeline=wav_mode=false;source_result=3u;return false;}
        }
        esp_rom_printf("MYYK HIRES PIPE ENABLED=%u PREFILL=%u WINDOW_COUNT=%u CACHE_BYTES=%u MODE=%s WIRE=UNVERIFIED\n",(unsigned)wav_hires_pipeline,hires_prefill,ST_HIRES_LINES,ST_HIRES_LINES*ST_LINE_BYTES,wav_src.service->hires_runs?"FAT_RUNS_DIGITAL":"CONTIGUOUS_DIGITAL");
        if(!wav_hires_pipeline){
            esp_rom_printf("MYYK SOURCE START REJECT REASON=HIRES_MAP_OR_ASYNC_UNAVAILABLE\n");
            myy_wav_close(&wav_src);wav_mode=false;source_result=3u;return false;
        }
    }
    wav_data_crc=wav_slot_crc=~0u;wav_pace_hz=0;
    source_dac_open_us=source_dac_close_us=source_dac_volume_max_us=0;
    source_active_poll_gap=0;source_exclude_gap=false;
    if(!stream_begin_case()){
        myy_wav_close(&wav_src);source_result=3u;wav_hires_pipeline=wav_mode=false;stream_state=2u;esp_rom_printf("MYYK %s RESULT=FAIL REASON=START WAV_ERR=%u DAC_READY=%u\n",wav_src.mp3?"MP3":wav_src.flac?"FLAC":"WAV",wav_error,(unsigned)myy_s31_dac_is_ready());return false;
    }
    if(wav_prefix){
        wav_hp_armed=true;
        uint32_t begin=cyc();bool opened=myy_s31_dac_wav_open();
        source_dac_open_us=(unsigned)((uint32_t)(cyc()-begin)/320u);source_exclude_gap=true;
        if(!opened){myy_s31_dac_hold_reset();stream_finish(3u,"DAC_OPEN");return false;}
        wav_analog=true;
        esp_rom_printf("MYYK SOURCE ANALOG OPEN RESULT=PASS RATE=%u LEVEL=1 ATTEN_DB=%d WIRE=UNVERIFIED\n",stream_rate,myy_tone_db(1u));
        /* Restore the requested safe level while the prefix still contains
         * only silence (including level zero and a one-frame suffix). */
        if(source_ctl.volume!=source_ctl.applied){
            uint32_t begin_volume=cyc();
            bool ok=myy_s31_wav_clock_check(1u)&&myy_source_volume_ready(pcm_ready,stream_ring.completed,stream_rate)&&myy_s31_dac_source_volume(source_ctl.volume);
            source_dac_volume_max_us=(unsigned)((uint32_t)(cyc()-begin_volume)/320u);
            if(!ok){stream_finish(3u,"DAC_VOLUME_RESTORE");return false;}
            source_ctl.applied=source_ctl.volume;
            esp_rom_printf("MYYK SOURCE VOLUME_RESTORE=%u RESULT=PASS SILENT_PREFIX=1\n",source_ctl.applied);
        }
        wav_prefix=false;
    }
    if(source_offset&&wav_src.info.bits!=32u)esp_rom_printf("MYYK SOURCE SEEK RESULT=PASS OFFSET=%u PAUSED=%u\n",(unsigned)source_offset,(unsigned)source_ctl.paused);
    return true;
}
bool myy_s31_source_start_sd_test(const fs_entry *e){
    if(!e||myy_source_format(e->name)!=2u)return false;
    sd_test_request=true;bool ok=source_start_at(e,0,false,MYY_TONE_DEFAULT_LEVEL);sd_test_request=false;return ok;
}
static bool source_start(const fs_entry *selected){return source_start_at(selected,0,false,MYY_TONE_DEFAULT_LEVEL);}
bool myy_s31_source_seek(const fs_entry *e,unsigned pos){
    if(!e||(!myy_s31_wav_active()&&!source_seek_pending)||pos>1000u)return false;
#if MYY_MP3_PLAYER && MYY_NORMAL_PLAYER
    if(source_seek_pending&&wav_src.mp3_open_pending){source_seek_permille=pos;return true;}
#endif
#if MYY_WAV_CONTINUOUS
    /* A queued but not yet played successor is not the UI-selected source.
     * Stop and reopen the explicitly selected entry, never seek B as A. */
    cross_next.ready=false;
    if(cross_notice){bool paused=source_ctl.paused;unsigned level=source_ctl.volume;
        stream_finish(4u,"CROSS_SEEK");cross_notice=false;if(source_result!=4u)return false;
        return source_start_at(e,pos,paused,level);
    }
#endif
    bool paused=source_ctl.paused;unsigned level=source_ctl.volume;
    uint64_t target=myy_wav_target(&wav_src,pos);
    bool compressed=wav_src.flac||wav_src.mp3;
    /* PCM seeks can retain the file handle, including validated FAT checkpoints. */
    bool reuse=!compressed||target>=wav_src.frames||wav_src.mp3_fast||wav_src.flac;
    esp_rom_printf("MYYK SOURCE SEEK REQUEST PERMILLE=%u REUSE=%u\n",pos,(unsigned)reuse);
    if(source_seek_pending){
        source_seek_pending=false;
        if(!reuse)myy_wav_close(&wav_src);
    }else{
        source_keep_decoder=reuse;stream_finish(4u,"SEEK");source_keep_decoder=false;
        if(source_result!=4u)return false;
    }
    if(reuse){
        source_reset_for_seek(pos,paused,level);source_result=0;wav_error=0;
        wav_prefix=(wav_src.info.bits!=32u||MYY_SOURCE_ANALOG_HIGH)&&myy_source_analog_allowed((unsigned)wav_src.info.rate,MYY_SOURCE_ANALOG,MYY_SOURCE_ANALOG_HIGH,MYY_WAV_ANALOG,!wav_src.flac&&!wav_src.mp3);
        if(!compressed){
            wav_error=myy_wav_seek_pcm(&wav_src,source_offset);
            if(wav_error){myy_wav_close(&wav_src);source_result=3u;esp_rom_printf("MYYK SOURCE SEEK RESULT=FAIL ERR=%u\n",wav_error);return false;}
            esp_rom_printf("MYYK SOURCE SEEK TARGET=%u MODE=PCM_REUSE_HANDLE\n",(unsigned)source_offset);
            bool ok=source_launch();
            if(ok&&!source_offset)esp_rom_printf("MYYK SOURCE SEEK RESULT=PASS OFFSET=0 PAUSED=%u\n",(unsigned)paused);
            return ok;
        }
        uint32_t index_begin=cyc();wav_error=myy_wav_seek_index(&wav_src,pos,&source_offset);
        unsigned index_us=(uint32_t)(cyc()-index_begin)/320u;
            if(wav_src.mp3&&wav_src.mp3_indexing){source_index_slices=1u;source_index_total_us=index_us;source_index_max_us=index_us;}
        if(wav_error){myy_wav_close(&wav_src);source_result=3u;esp_rom_printf("MYYK SOURCE SEEK INDEX RESULT=FAIL ERR=%u\n",wav_error);return false;}
        if(!wav_src.mp3_indexing&&wav_src.frames>source_offset){myy_wav_close(&wav_src);return source_start_at(e,pos,paused,level);}
        esp_rom_printf("MYYK SOURCE SEEK INDEX FROM=%u TARGET=%u MP3_INDEX=%u FLAC_TABLE=%u INDEX_PENDING=%u CACHE_HEADERS=%u INDEX_CPU_US=%u DURATION=%s\n",(unsigned)wav_src.frames,(unsigned)source_offset,(unsigned)wav_src.mp3_indexed,(unsigned)wav_src.flac_indexed,(unsigned)wav_src.mp3_indexing,wav_src.mp3_cache_headers,index_us,wav_src.mp3&&!wav_src.mp3_indexed?"ESTIMATED":"EXACT");
        esp_rom_printf("MYYK SOURCE SEEK TARGET=%u FROM=%u MODE=REUSE_DECODER\n",(unsigned)source_offset,(unsigned)wav_src.frames);
        if(!wav_src.mp3_indexing&&wav_src.frames==source_offset)return source_launch();
        source_seek_pending=true;return true;
    }
    bool ok=source_start_at(e,pos,paused,level);
    if(ok&&!source_offset)esp_rom_printf("MYYK SOURCE SEEK RESULT=PASS OFFSET=0 PAUSED=%u\n",(unsigned)paused);
    return ok;
}
bool myy_s31_wav_start(void){return source_start(0);}
bool myy_s31_source_start_entry(const fs_entry *e){return e&&source_start(e);}
bool myy_s31_source_start_entry_level(const fs_entry *e,unsigned level){return e&&source_start_at(e,0,false,myy_source_level(level));}
bool myy_s31_source_start_entry_at_level(const fs_entry *e,unsigned pos,unsigned level){return e&&pos<=999u&&source_start_at(e,pos,false,myy_source_level(level));}
/* Core0 snapshot: descriptor completion, excluding prefix/pause/tail silence.
 * No change to IRQ or verification schedule. Not a DAC wire timestamp. */
static myy_track_cursor source_cursor(void){
    uint32_t completed=stream_ring.completed;FENCE();
    myy_track_cursor track=source_ctl.retired_track;uint64_t snapshot;
    (void)myy_source_dma_snapshot(&source_ctl,completed,&snapshot,&track);return track;
}
#if MYY_WAV_CONTINUOUS
void myy_s31_source_cross_offer(const fs_entry *e,unsigned index){
    if(stream_rate>48000u||!e||!cross_can_join()||!myy_s31_wav_active()||!wav_analog||
       source_ctl.hold||source_ctl.paused||wav_prefix||irq_fault){cross_next.ready=false;
#if MYY_MP3_CONTINUOUS && MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME && MYY_MP3_GAPLESS_TRIM
        myy_mp3_successor_cancel();
#endif
#if MYY_FLAC_CONTINUOUS
        myy_flac_successor_cancel();
#endif
        return;}
    if(myy_wav_successor_matches(&cross_next,wav_src.service,e,index))return;
    cross_next.ready=false;
    if(wav_eof)return;
    uint32_t now=cyc(),done=stream_ring.completed;FENCE();
    uint32_t offer_period=80000000u;
#if MYY_MP3_CONTINUOUS && MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME && MYY_MP3_GAPLESS_TRIM
    uint64_t scan_need;
    if(myy_mp3_successor_need(&wav_src,e,&scan_need))offer_period=8000000u;
#endif
    if(pcm_ready-done!=MYY_PCM_POOL||(uint32_t)(now-cross_offer_at)<offer_period)return;
    cross_offer_at=now;
    unsigned format=myy_source_format(e->name);
#if MYY_MP3_CONTINUOUS && MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME && MYY_MP3_GAPLESS_TRIM
    if(format!=3u)myy_mp3_successor_cancel();
#endif
#if !MYY_CROSS_FORMAT
    if(format!=(wav_src.mp3?3u:wav_src.flac?2u:1u))return;
#endif
#if MYY_FLAC_CONTINUOUS
    if(format!=2u)myy_flac_successor_cancel();
#endif
    if(format==2u){
#if MYY_FLAC_CONTINUOUS
        if(myy_flac_successor_prepare(&wav_src,e,&cross_next.info,cross_next.raw,cross_next.words)){
            cross_next.service=wav_src.service;cross_next.entry=*e;cross_next.index=index;
            cross_next.mp3=false;cross_next.flac=cross_next.ready=true;
            esp_rom_printf("MYYK CROSS FLAC READY INDEX=%u RATE=%u FRAMES=%u CACHE_ONLY=1 FRAME_CRC=PASS\n",index+1u,stream_rate,MYY_I2S_FRAMES);
        }else{
            uint64_t need;
            if(myy_flac_successor_need(&wav_src,e,&need))esp_rom_printf("MYYK CROSS FLAC STAGE NEED OFFSET=%u CACHE_ONLY=1\n",(unsigned)need);
        }
#endif
        return;
    }
    if(format==3u){
#if MYY_MP3_CONTINUOUS && MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME
        if(myy_mp3_successor_prepare(&wav_src,e,&cross_next.info,cross_next.raw,cross_next.words)){
            cross_next.service=wav_src.service;cross_next.entry=*e;cross_next.index=index;
            cross_next.flac=false;cross_next.mp3=cross_next.ready=true;
            esp_rom_printf("MYYK CROSS MP3 READY INDEX=%u RATE=%u FRAMES=%u CACHE_ONLY=1 TRIM_BUILD=%u\n",index+1u,stream_rate,MYY_I2S_FRAMES,(unsigned)MYY_MP3_GAPLESS_TRIM);
        }
#endif
        return;
    }
    if(format==1u&&myy_wav_successor_prepare(&cross_next,wav_src.service,e,index,wav_src.info))
        esp_rom_printf("MYYK CROSS WAV READY INDEX=%u RATE=%u FRAMES=%u CACHE_ONLY=1\n",index+1u,stream_rate,MYY_I2S_FRAMES);
}
bool myy_s31_source_cross_take(unsigned *index){
    if(!index||!cross_notice||source_cursor().generation!=source_generation)return false;
    *index=cross_index;cross_notice=false;
    if(wav_src.mp3)esp_rom_printf("MYYK CROSS MP3 TRIM ACTIVE=%u VERIFIED=%u BEGIN=%u END=%u AUDIBLE=%u\n",
        (unsigned)wav_src.trim_active,(unsigned)wav_src.trim_count_verified,(unsigned)myy_wav_begin(&wav_src),
        (unsigned)myy_wav_end(&wav_src),(unsigned)myy_wav_duration_frames(&wav_src));
    esp_rom_printf("MYYK CROSS FORMAT FROM=%u TO=%u PREV_FLAC_MD5=%u BOUNDARIES=%u\n",cross_from_format,wav_src.mp3?3u:wav_src.flac?2u:1u,cross_from_md5,(unsigned)cross_boundaries);
    esp_rom_printf("MYYK CROSS %s DMA BOUNDARY INDEX=%u GEN=%u I2S_RESTART=0 DAC_RESTART=0 BOUNDARIES=%u SCOPE=DMA_BLOCK_COMPLETE\n",wav_src.mp3?"MP3":wav_src.flac?"FLAC":"WAV",cross_index+1u,(unsigned)source_generation,(unsigned)cross_boundaries);
    return true;
}
#endif
static uint64_t source_position(void){
    if(source_seek_pending)return myy_wav_audible_position(&wav_src,wav_src.frames);
    myy_track_cursor track=source_cursor();
#if MYY_WAV_CONTINUOUS
    if(cross_notice){if(track.generation!=cross_previous_gen)return cross_previous_duration;uint64_t pos=cross_previous_offset+track.frames;return pos>cross_previous_duration?cross_previous_duration:pos;}
#endif
    uint64_t played=track.generation==source_generation?track.frames:0u;
    return myy_wav_audible_position(&wav_src,source_offset+played);
}
static uint64_t source_duration_frames(void){
#if MYY_WAV_CONTINUOUS
    if(cross_notice&&!source_seek_pending)return cross_previous_duration;
#endif
    return myy_wav_duration_frames(&wav_src);
}
unsigned myy_s31_source_progress(void){
    return (myy_s31_wav_active()||source_seek_pending)&&source_duration_frames()?(unsigned)(source_position()*1000u/source_duration_frames()):0u;
}
unsigned myy_s31_source_seconds(void){return (myy_s31_wav_active()||source_seek_pending)&&wav_src.info.rate?(unsigned)(source_position()/wav_src.info.rate):0u;}
unsigned myy_s31_source_duration(void){return (myy_s31_wav_active()||source_seek_pending)&&wav_src.info.rate?(unsigned)(source_duration_frames()/wav_src.info.rate):0u;}
#endif
