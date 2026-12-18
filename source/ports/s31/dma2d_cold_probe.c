/* Native, exclusive cold DMA2D probe, based on the supplied ESP-IDF
 * v6.1 dma2d_connect(), dma2d_hal_init(), dma2d_ll.h, and basic tests.
 * No SDK driver, allocator, ISR or RTOS. One bounded transaction at a time.
 * Run BEFORE GDMA/PPA, with core1 parked. */
#include <stdint.h>
#include <stdbool.h>
#include "dma2d_policy.h"
#include "soc/soc.h"
#include "soc/dma2d_struct.h"
#include "soc/hp_sys_clkrst_struct.h"
#include "soc/hp_system_struct.h"
#include "soc/cache_reg.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define EXT EXT_RAM_BSS_ATTR
#else
#define EXT __attribute__((section(".ext_ram.bss.myy")))
#endif
extern int esp_rom_printf(const char *, ...);
extern bool myy_s31_cache_sync(void *,uint32_t,uint32_t);
#define BARRIER() __asm__ volatile("fence iorw,iorw":::"memory")
#define LIMIT 30000000u
#define N 16384u
#define G 128u
#define OWN (1u<<31)
#define EOF_BIT (1u<<30)
#define TWO_D (1u<<29)
#define ERR_EOF (1u<<28)
typedef struct { uint32_t w0,w1,w2,buf,next,pad; } descriptor;
_Static_assert(sizeof(descriptor)==24,"SDK descriptor size");
typedef union { descriptor d; uint8_t line[64]; } desc_slot;
_Static_assert(sizeof(desc_slot)==64,"descriptor cache isolation");
static _Alignas(64) desc_slot td,rd;
static EXT _Alignas(128) uint8_t src[N+2*G],dst[N+2*G];
static inline uint32_t now(void){uint32_t x;__asm__ volatile("csrr %0,mcycle":"=r"(x));return x;}
static bool expired(uint32_t t){return (uint32_t)(now()-t)>=LIMIT;}

static void cold_init(void){
    HP_SYS_CLKRST.dma2d_ctrl0.reg_dma2d_sys_clk_en=1;
    HP_SYS_CLKRST.dma2d_ctrl0.reg_dma2d_rst_en=1;
    BARRIER();
    HP_SYS_CLKRST.dma2d_ctrl0.reg_dma2d_rst_en=0;
    BARRIER();
    /* sdk dma2d_hal_init: PMU control, shutdown mode in low power */
    HP_SYSTEM.sys_dma2d_mem_lp_ctrl.sys_2ddma_mem_force_ctrl=0;
    HP_SYSTEM.sys_dma2d_mem_lp_ctrl.sys_2ddma_mem_lp_en=0;
    HP_SYSTEM.sys_dma2d_mem_lp_ctrl.sys_2ddma_mem_lp_mode=2;
    DMA2D.rst_conf.clk_en=1;
    DMA2D.rst_conf.axim_rd_rst=1;
    DMA2D.rst_conf.axim_rd_rst=0;
    DMA2D.rst_conf.axim_wr_rst=1;
    DMA2D.rst_conf.axim_wr_rst=0;
    DMA2D.out_arb_config.val=0;
    DMA2D.in_arb_config.val=0;
    /* Leave address window and unused channels at hardware reset defaults,
     * matching SDK. Only statically bounded buffers submitted here. */
    BARRIER();
    esp_rom_printf("MYYK D2 COLD AXI=%08x RST=%08x PMU=%08x\n",
       DMA2D.axi_err.val,DMA2D.rst_conf.val,HP_SYSTEM.sys_dma2d_mem_lp_ctrl.val);
    esp_rom_printf("MYYK D2 WINDOWS=%08x/%08x %08x/%08x\n",
       DMA2D.intr_mem_start_addr.val,DMA2D.intr_mem_end_addr.val,
       DMA2D.extr_mem_start_addr.val,DMA2D.extr_mem_end_addr.val);
}
static bool configure(unsigned ch,bool two){
    volatile dma2d_out_chn_reg_t *o=&DMA2D.out_channel[ch];
    volatile dma2d_in_chn_reg_t *r=&DMA2D.in_channel[ch];
    uint32_t t=now();
    /* SDK connect resets TX first, then RX. No global reset per transfer. */
    o->out_link_conf.outlink_stop_chn=1;
    o->out_conf0.out_cmd_disable_chn=1;
    while(!o->out_state.out_reset_avail_chn){if(expired(t))return false;}
    o->out_conf0.out_rst_chn=1;
    o->out_conf0.out_rst_chn=0;
    o->out_conf0.out_cmd_disable_chn=0;
    o->out_peri_sel.out_peri_sel_chn=4;
    o->out_conf0.out_reorder_en_chn=0;
    o->out_conf0.out_dscr_port_en_chn=0;
    o->out_conf0.out_check_owner_chn=0;
    o->out_conf0.out_auto_wrback_chn=0;
    o->out_conf0.out_eof_mode_chn=1;
    o->out_conf0.outdscr_burst_en_chn=1;
    o->out_conf0.out_mem_burst_length_chn=two?4:3;
    o->out_conf0.out_page_bound_en_chn=1;
    o->out_conf0.out_macro_block_size_chn=3;
    o->out_color_convert.out_color_input_sel_chn=7;
    o->out_color_convert.out_color_3b_proc_en_chn=0;
    o->out_color_convert.out_color_output_sel_chn=2;
    o->out_int_ena.val=0;
    o->out_int_clr.val=0x1fff;

    r->in_link_conf.inlink_stop_chn=1;
    r->in_conf0.in_cmd_disable_chn=1;
    t=now();
    while(!r->in_state.in_reset_avail_chn){if(expired(t))return false;}
    r->in_conf0.in_rst_chn=1;
    r->in_conf0.in_rst_chn=0;
    r->in_conf0.in_cmd_disable_chn=0;
    r->in_peri_sel.in_peri_sel_chn=3;
    r->in_conf0.in_mem_trans_en_chn=1;
    r->in_conf0.in_reorder_en_chn=0;
    r->in_conf0.in_dscr_port_en_chn=0;
    r->in_conf0.in_check_owner_chn=0;
    r->in_link_conf.inlink_auto_ret_chn=0;
    r->in_conf0.indscr_burst_en_chn=1;
    r->in_conf0.in_mem_burst_length_chn=two?4:3;
    r->in_conf0.in_page_bound_en_chn=1;
    r->in_conf0.in_macro_block_size_chn=3;
    /* RX CSC exists on channel 0 only. */
    if(ch==0){
        r->in_color_convert.in_color_input_sel_chn=7;
        r->in_color_convert.in_color_3b_proc_en_chn=0;
        r->in_color_convert.in_color_output_sel_chn=1;
    }
    r->in_int_ena.val=0;
    r->in_int_clr.val=0x3fff;
    BARRIER();
    return !o->out_conf0.out_dscr_port_en_chn &&
           !r->in_conf0.in_dscr_port_en_chn &&
           !o->out_conf0.out_auto_wrback_chn &&
           !o->out_conf0.out_check_owner_chn &&
           !r->in_conf0.in_check_owner_chn &&
           r->in_conf0.in_mem_trans_en_chn;
}
static bool parked(unsigned ch){
    volatile dma2d_out_chn_reg_t *o=&DMA2D.out_channel[ch];
    volatile dma2d_in_chn_reg_t *r=&DMA2D.in_channel[ch];
    return o->out_link_conf.outlink_park_chn&&r->in_link_conf.inlink_park_chn&&
        o->out_state.out_state_chn==0&&r->in_state.in_state_chn==0&&
        o->out_state.out_reset_avail_chn&&r->in_state.in_reset_avail_chn&&
        !DMA2D.axi_err.rd_fifo_cnt&&!DMA2D.axi_err.rd_bak_fifo_cnt&&
        !DMA2D.axi_err.wr_fifo_cnt&&!DMA2D.axi_err.wr_bak_fifo_cnt;
}
static uint8_t test_byte(unsigned i,unsigned seed){
    if(seed==0)return (uint8_t)(i+0x45u);
    uint32_t x=i+seed*0x9e3779b9u;
    x ^= x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
    return (uint8_t)x;
}
static bool run_case(unsigned ch,bool two,unsigned seed){
    const char *name=two?"2D-128x128":"1D-16K";
    volatile dma2d_out_chn_reg_t *o=&DMA2D.out_channel[ch];
    volatile dma2d_in_chn_reg_t *r=&DMA2D.in_channel[ch];
    if(!configure(ch,two)){esp_rom_printf("MYYK D2 CONFIG FAIL\n");return false;}
    for(unsigned i=0;i<sizeof(src);i++){src[i]=0xa5;dst[i]=0x5a;}
    for(unsigned i=0;i<N;i++){src[G+i]=test_byte(i,seed);dst[G+i]=0;}
    if(!myy_s31_cache_sync(src,sizeof(src),CACHE_WRITEBACK_ENA)||
       !myy_s31_cache_sync(dst,sizeof(dst),CACHE_WRITEBACK_ENA)){
        esp_rom_printf("MYYK D2 PRE CACHE FAIL\n");return false;
    }
    /* Exact SDK basic-test dimensions; linear 16K uses upper length bits. */
    td.d=(descriptor){.w0=OWN|EOF_BIT,.w1=(1u<<28)|(1u<<14)|1u,.buf=(uint32_t)(uintptr_t)(src+G)};
    rd.d=(descriptor){.w0=OWN,.w1=(1u<<28)|1u,.buf=(uint32_t)(uintptr_t)(dst+G)};
    if(two){
        td.d.w0=OWN|EOF_BIT|TWO_D|(128u<<14)|128u;
        rd.d.w0=OWN|TWO_D|(128u<<14)|128u;
        td.d.w1=rd.d.w1=(1u<<28)|(128u<<14)|128u;
    }
    BARRIER();
    /* SDK synchronizes descriptor cache lines too. Internal SRAM in this port
     * is directly addressed, but maintain the same explicit cache protocol. */
    if(!myy_s31_cache_sync(&td,sizeof(td),CACHE_WRITEBACK_ENA)||
       !myy_s31_cache_sync(&rd,sizeof(rd),CACHE_WRITEBACK_ENA)){
        esp_rom_printf("MYYK D2 DESC CACHE FAIL\n");return false;
    }
    uint32_t before=DMA2D.axi_err.val;
    o->out_link_addr.outlink_addr_chn=(uint32_t)(uintptr_t)&td;
    r->in_link_addr.inlink_addr_chn=(uint32_t)(uintptr_t)&rd;
    esp_rom_printf("MYYK D2 %s CH=%u PRE AXI=%08x CONF=%08x/%08x CSC=%08x/%08x\n",
        name,ch,before,r->in_conf0.val,o->out_conf0.val,r->in_color_convert.val,o->out_color_convert.val);
    esp_rom_printf("MYYK D2 ADDR TX=%08x RX=%08x SRC=%08x DST=%08x\n",
        (unsigned)(uintptr_t)&td,(unsigned)(uintptr_t)&rd,
        (unsigned)(uintptr_t)(src+G),(unsigned)(uintptr_t)(dst+G));
    esp_rom_printf("MYYK D2 DESC TX=%08x/%08x RX=%08x/%08x\n",td.d.w0,td.d.w1,rd.d.w0,rd.d.w1);
    BARRIER();
    uint32_t start=now();
    o->out_link_conf.outlink_start_chn=1;
    r->in_link_conf.inlink_start_chn=1;
    bool done=false;
    /* RID is diagnostic; response errors and descriptor/FIFO errors remain fatal.
     * Wait for EOF AND quiescence, or timeout.
     * Never examine a destination while the DMA may still own it. */
    do{
        BARRIER();
        if((r->in_int_raw.val&2u)&&(o->out_int_raw.val&8u)&&parked(ch)){
            done=true;break;
        }
    }while(!expired(start));
    uint32_t elapsed=now()-start,rr=r->in_int_raw.val,tr=o->out_int_raw.val,ax=DMA2D.axi_err.val;
    bool safe=parked(ch);
    esp_rom_printf("MYYK D2 %s RAW=%08x/%08x AXI=%08x CYCLES=%u DONE=%u SAFE=%u\n",
        name,rr,tr,ax,elapsed,(unsigned)done,(unsigned)safe);
    if(!safe)return false;
    if(!myy_s31_cache_sync(&rd,sizeof(rd),CACHE_INVALIDATE_ENA)||
       !myy_s31_cache_sync(&td,sizeof(td),CACHE_INVALIDATE_ENA)||
       !myy_s31_cache_sync(dst,sizeof(dst),CACHE_INVALIDATE_ENA)||
       !myy_s31_cache_sync(src,sizeof(src),CACHE_INVALIDATE_ENA))return false;
    uint32_t w0=rd.d.w0,w1=rd.d.w1;
    bool desc=!(w0&(OWN|ERR_EOF))&&(w0&EOF_BIT)&&
       r->in_suc_eof_des_addr.val==(uint32_t)(uintptr_t)&rd&&
       (td.d.w0&OWN)&&o->out_eof_des_addr.val==(uint32_t)(uintptr_t)&td;
    if(two)desc=desc&&(w0&TWO_D)&&(w0&0x3fffu)==128u&&((w0>>14)&0x3fffu)==128u;
    else desc=desc&&!(w0&TWO_D)&&(w0&0x3fffu)==0&&((w0>>14)&0x3fffu)==0&&
       (w1&0x3fffu)==1&&((w1>>14)&0x3fffu)==1;
    unsigned errors=0,source=0,guard=0;
    for(unsigned i=0;i<N;i++){
        uint8_t x=test_byte(i,seed);
        errors+=dst[G+i]!=x;source+=src[G+i]!=x;
    }
    for(unsigned i=0;i<G;i++){
        guard+=(src[i]!=0xa5)+(src[N+G+i]!=0xa5)+(dst[i]!=0x5a)+(dst[N+G+i]!=0x5a);
    }
    esp_rom_printf("MYYK D2 WRITEBACK RX=%08x/%08x TX=%08x EOF=%08x/%08x DESC=%u\n",
        w0,w1,td.d.w0,r->in_suc_eof_des_addr.val,o->out_eof_des_addr.val,(unsigned)desc);
    esp_rom_printf("MYYK D2 %s BYTES=%u ERR=%u SOURCE=%u GUARD=%u\n",
        name,N,errors,source,guard);
    bool data_ok=!errors&&!source&&!guard;
    esp_rom_printf("MYYK D2 DATA=%u HW=%u DESC=%u AXI_ERR=%03x\n",(unsigned)data_ok,(unsigned)done,(unsigned)desc,ax&0xfffu);
    esp_rom_printf("MYYK D2 RID PRE=%u POST=%u RRESP=%u WRESP=%u\n",
        myy_d2_rid(before),myy_d2_rid(ax),(ax>>4)&15u,(ax>>8)&15u);
    if(myy_d2_rid(ax))esp_rom_printf("MYYK D2 RID WARNING (data-verified probe)\n");
    bool pass=done&&safe&&desc&&data_ok&&!myy_d2_response_fault(before)&&
        !myy_d2_response_fault(ax)&&myy_d2_queues_empty(ax)&&
        !(rr&0x3ffcu)&&!(tr&0x1ff4u);
    esp_rom_printf("MYYK D2 %s %s\n",name,pass?"PASS":"FAIL");
    return pass;
}
bool myy_s31_dma2d_cold_probe(void){
    cold_init();
    if(!run_case(0,false,0))return false;
    if(!run_case(0,true,1))return false;
    if(!run_case(1,false,2))return false;
    if(!run_case(1,true,3))return false;
    esp_rom_printf("MYYK S31 DMA2D COLD PASS\n");
    return true;
}
