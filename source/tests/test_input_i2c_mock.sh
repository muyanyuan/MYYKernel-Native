#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir "$T/soc"
cat > "$T/soc/i2c_struct.h" <<'C'
#include <stdint.h>
typedef struct {uint32_t val;} reg;
typedef struct {
struct {uint32_t val,ms_mode,arbitration_en,clk_en,conf_upgate,trans_start;} ctr;
struct {unsigned nonfifo_en,tx_fifo_rst,rx_fifo_rst;} fifo_conf;
struct {unsigned scl_filter_thres,sda_filter_thres,scl_filter_en,sda_filter_en;} filter_cfg;
struct {unsigned scl_low_period;} scl_low_period;
struct {unsigned scl_high_period,scl_wait_high_period;} scl_high_period;
struct {unsigned sda_hold_time;} sda_hold;
struct {unsigned sda_sample_time;} sda_sample;
struct {unsigned scl_rstart_setup_time;} scl_rstart_setup;
struct {unsigned scl_stop_setup_time;} scl_stop_setup;
struct {unsigned scl_start_hold_time;} scl_start_hold;
struct {unsigned scl_stop_hold_time;} scl_stop_hold;
struct {unsigned time_out_value,time_out_en;} to;
struct {unsigned bus_busy,rxfifo_cnt;} sr;
struct {uint32_t val,command_done;} command[8];
struct {uint32_t val,fifo_rdata;} data;
reg int_ena,int_clr,int_raw;
} i2c_dev_t;
extern i2c_dev_t mock_hw;
#define DR_REG_I2C0_BASE ((uintptr_t)&mock_hw)
C
cat > "$T/soc/hp_sys_clkrst_reg.h" <<'C'
#define HP_SYS_CLKRST_I2C0_CTRL0_REG 0
#define HP_SYS_CLKRST_REG_I2C0_APB_CLK_EN 1u
#define HP_SYS_CLKRST_REG_I2C0_RST_EN 2u
#define HP_SYS_CLKRST_REG_I2C0_CLK_EN 16u
#define HP_SYS_CLKRST_REG_I2C0_CLK_SRC_SEL 8u
#define HP_SYS_CLKRST_REG_I2C0_CLK_DIV_NUM 0
#define HP_SYS_CLKRST_REG_I2C0_CLK_DIV_NUMERATOR 0
#define HP_SYS_CLKRST_REG_I2C0_CLK_DIV_DENOMINATOR 0
C
cat > "$T/mock.c" <<'C'
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "soc/i2c_struct.h"
#include "touch_model.h"
#define SCL 47u
#define SDA 48u
#define ADDR 0x15u
#define I2C0_SCL_PAD_IN_IDX 68u
#define I2C0_SDA_PAD_IN_IDX 69u
#define I2C0_SCL_PAD_OUT_IDX 68u
#define I2C0_SDA_PAD_OUT_IDX 69u
#define GPIO_FUNC0_OUT_SEL_CFG_REG 1024u
#define GPIO_FUNC0_IN_SEL_CFG_REG 2048u
#define GPIO_FUNC36_OE_SEL 512u
#define SIG_GPIO_OUT_IDX 256u
#define GPIO_SIG0_IN_SEL 128u
static uint32_t regs[4096];
#define REG_READ(a) regs[a]
#define REG_WRITE(a,v) (regs[a]=(v))
#define REG_SET_BIT(a,v) (regs[a]|=(v))
#define REG_CLR_BIT(a,v) (regs[a]&=~(v))
#define REG_SET_FIELD(a,f,v) ((void)(a),(void)(f),(void)(v))
i2c_dev_t mock_hw;
static bool lines=true;
static unsigned sim_error,sim_n=1,sim_data=0xb7,clear_calls,sw_calls,elapsed;
static void out(unsigned p,bool high){(void)p;(void)high;}
static bool in(unsigned p){(void)p;return lines;}
static bool recover_bus(unsigned *p){clear_calls++;*p=0;return lines;}
static bool busread_sw(uint8_t a,uint8_t r,uint8_t *v,unsigned n){(void)a;(void)r;sw_calls++;memset(v,0,n);return true;}
static uint32_t mock_cycles(void){return ++elapsed;}
#define MYY_I2C_MOCK_CYCLES mock_cycles
static void esp_rom_delay_us(uint32_t us){
    (void)us;
    if(sim_error==99)return; /* hardware never finishes */
    if(sim_error){mock_hw.int_raw.val=sim_error;return;}
    mock_hw.int_raw.val=1u<<7;mock_hw.sr.rxfifo_cnt=sim_n;
    mock_hw.command[sim_n==1?5:6].command_done=1;
    mock_hw.data.fifo_rdata=sim_data;
}
#define esp_rom_printf printf
/* Avoid a duplicate inclusion of mock struct definitions. */
#include "input_i2c_hw.inc"
int main(void){
#if MYY_I2C_BACKEND
    assert(!ih_owned&&!ih_attached);
    regs[0]=1;assert(!ih_open());assert(regs[0]==1);
    regs[0]=0;assert(ih_open());
    uint8_t b[15]={0};
    unsigned in0=GPIO_FUNC0_IN_SEL_CFG_REG+4*68u,in1=in0+4;
    regs[in0]=0x12;regs[in1]=0x34;
    assert(ih_read(ADDR,0xa7,b,1));assert(b[0]==0xb7&&ih.ok[0]==1);
    assert(regs[in0]==0x12&&regs[in1]==0x34&&!ih_attached);
    assert(regs[GPIO_FUNC0_OUT_SEL_CFG_REG+4*SCL]==(SIG_GPIO_OUT_IDX|GPIO_FUNC36_OE_SEL));
    mock_hw.int_raw.val=0;mock_hw.command[5].command_done=0;sim_n=7;sim_data=0;
    assert(ih_read(ADDR,0,b,7)&&ih.ok[0]==2);
    mock_hw.int_raw.val=0;mock_hw.command[6].command_done=0;sim_n=1;sim_error=1u<<10;
    ih.state=1;ih.mask=3;
    assert(!busread(0x34,0x49,b,1));assert(ih.state==2&&ih.mask==0&&!ih_owned&&!ih_attached&&ih.reason==MYY_I2C_ERR_NACK);
    assert(regs[0]==0&&clear_calls==1&&sw_calls==0);
    assert(busread(0x34,0x49,b,1)&&sw_calls==1);
    assert(ih_open());mock_hw.int_raw.val=0;mock_hw.command[5].command_done=0;sim_error=99;
    assert(!ih_read(ADDR,0,b,1)&&ih.reason==MYY_I2C_ERR_TIMEOUT&&!ih_owned);
    assert(ih_open());lines=false;assert(!ih_read(ADDR,0,b,1)&&ih.reason==MYY_I2C_ERR_BUSY&&ih.recover_fail==1);
    puts("PASS input I2C runtime mock: route restoration, ownership, read path, NACK, timeout, stuck bus, sticky software fallback");
#else
    uint8_t b;myy_input_i2c_qualify(true,true);assert(ih.state==2&&busread(ADDR,0,&b,1));
    puts("PASS input I2C disabled software fallback");
#endif
    return 0;
}
C
sed -i '1i #pragma once' "$T/soc/i2c_struct.h"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-variable -I "$T" -I ports/s31 -fsanitize=undefined "$T/mock.c" -o "$T/mock"
"$T/mock"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-variable -DMYY_INPUT_HW_I2C=0 -I "$T" -I ports/s31 -fsanitize=undefined "$T/mock.c" -o "$T/mock_off"
"$T/mock_off"
${CC:-cc} -std=c11 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-variable -DMYY_TOUCH_I2C_KHZ=100 -I "$T" -I ports/s31 -fsanitize=undefined "$T/mock.c" -o "$T/mock_100"
"$T/mock_100"
