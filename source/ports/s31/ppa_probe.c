/* S31 native PPA fill / 2D-DMA diagnostic. Exclusive early boot, before core1.
 * RGB565, aligned destination, no RTOS or high-level driver.
 * Register programming follows the supplied S31 ppa_ll.h and dma2d_ll.h. */
#include <stdint.h>
#include <stdbool.h>
#include "dma2d_policy.h"
#include "ppa_color.h"
#include "render.h"
#include "watchdog_probe.h"
#include "soc/soc.h"
#include "soc/ppa_struct.h"
#include "soc/dma2d_struct.h"
#include "soc/dma2d_channel.h"
#include "soc/hp_sys_clkrst_struct.h"
#include "soc/hp_system_struct.h"
#include "soc/cache_reg.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define EXTERNAL EXT_RAM_BSS_ATTR
#else
#define EXTERNAL __attribute__((section(".ext_ram.bss.myy")))
#endif
extern int esp_rom_printf(const char *,...);
extern bool myy_s31_cache_sync(void *,uint32_t,uint32_t);
#define FENCE() __asm__ volatile("fence iorw,iorw":::"memory")
#define OWNER (1u<<31)
#define EOF_BIT (1u<<30)
#define ERR_EOF (1u<<28)
#define LIMIT 30000000u
#define W 480u
#define H 480u
#define GUARD 64u
#define CH 1u
typedef struct {uint32_t word0,word1,word2,buffer,next,pad;} desc2d;
_Static_assert(sizeof(desc2d)==24,"2D DMA descriptor layout");
static _Alignas(64) volatile desc2d rx;
static _Alignas(128) uint16_t small[64*32+2*GUARD];
static EXTERNAL _Alignas(128) uint16_t big[W*H+2*GUARD];
static inline uint32_t cycles(void){uint32_t n;__asm__ volatile("csrr %0,mcycle":"=r"(n));return n;}
static void reset_engines(void){
    HP_SYS_CLKRST.ppa_ctrl0.reg_ppa_sys_clk_en=1;
    HP_SYS_CLKRST.dma2d_ctrl0.reg_dma2d_sys_clk_en=1;
    HP_SYS_CLKRST.ppa_ctrl0.reg_ppa_rst_en=1;
    HP_SYS_CLKRST.dma2d_ctrl0.reg_dma2d_rst_en=1;
    FENCE();
    HP_SYS_CLKRST.ppa_ctrl0.reg_ppa_rst_en=0;
    HP_SYS_CLKRST.dma2d_ctrl0.reg_dma2d_rst_en=0;
    FENCE();
}
static void setup(void){
    reset_engines();
    HP_SYSTEM.sys_ppa_mem_lp_ctrl.sys_ppa_sprf_mem_force_ctrl=1;
    HP_SYSTEM.sys_ppa_mem_lp_ctrl.sys_ppa_sprf_mem_lp_en=0;
    HP_SYSTEM.sys_dma2d_mem_lp_ctrl.sys_2ddma_mem_force_ctrl=1;
    HP_SYSTEM.sys_dma2d_mem_lp_ctrl.sys_2ddma_mem_lp_en=0;
    DMA2D.rst_conf.clk_en=1;
    DMA2D.rst_conf.axim_rd_rst=1;
    DMA2D.rst_conf.axim_rd_rst=0;
    DMA2D.rst_conf.axim_wr_rst=1;
    DMA2D.rst_conf.axim_wr_rst=0;
    DMA2D.out_arb_config.val=0;
    DMA2D.in_arb_config.val=0;
    DMA2D.intr_mem_start_addr.val=0x2f000000u;
    DMA2D.intr_mem_end_addr.val=0x2f07ffffu;
    DMA2D.extr_mem_start_addr.val=0x40000000u;
    DMA2D.extr_mem_end_addr.val=0x53ffffffu;
    PPA.reg_conf.clk_en=1;
    PPA.int_ena.val=0;
    PPA.int_clr.val=0xf;
    volatile dma2d_in_chn_reg_t *c=&DMA2D.in_channel[CH];
    c->in_int_ena.val=0;
    c->in_int_clr.val=0x3fff;
    c->in_peri_sel.in_peri_sel_chn=SOC_DMA2D_TRIG_PERIPH_PPA_BLEND_RX;
    c->in_conf0.in_mem_trans_en_chn=0;
    c->in_conf0.in_dscr_port_en_chn=0;
    c->in_conf0.in_check_owner_chn=1;
    c->in_conf0.in_macro_block_size_chn=3;
    c->in_conf0.in_mem_burst_length_chn=3; /* 64 B */
    c->in_conf0.in_page_bound_en_chn=1;
    c->in_conf0.indscr_burst_en_chn=1;
    c->in_link_conf.inlink_auto_ret_chn=0;
    FENCE();
}
/* Early boot only: bounded cache operations and watchdog feeds on progress.
 * Keep the full pixel/guard test. Never feed inside a stalled DMA/cache wait. */
#define PPA_CACHE_STEP 16384u
static bool boot_cache_sync(void *buf, unsigned bytes, uint32_t op){
    uint8_t *p=buf;
    while(bytes){
        unsigned n=bytes>PPA_CACHE_STEP?PPA_CACHE_STEP:bytes;
        if(!myy_s31_cache_sync(p,n,op))return false;
        p+=n;bytes-=n;
        myy_rwdt_feed();
    }
    return true;
}
static bool fill_case(uint16_t *allocation,unsigned pw,unsigned ph,unsigned x,unsigned y,
                      unsigned w,unsigned h,uint16_t color,bool ext,const char *name){
    if(!w||!h||x>=pw||y>=ph||w>pw-x||h>ph-y||
       ((pw|x|w)&31u)||pw>W||ph>H)return false;
    uint16_t *dst=allocation+GUARD;
    unsigned count=pw*ph,bytes=(count+2u*GUARD)*2u;
    for(unsigned i=0;i<count+2u*GUARD;i++){
        allocation[i]=(uint16_t)~color;
        if((i&4095u)==4095u)myy_rwdt_feed();
    }
    myy_rwdt_feed();
    if(ext&&!boot_cache_sync(allocation,bytes,CACHE_WRITEBACK_INVALIDATE_ENA)){
        esp_rom_printf("MYYK PPA %s PRE CACHE FAIL\n",name);return false;
    }
    esp_rom_printf("MYYK PPA %s START buffer=%08x\n",name,(unsigned)(uintptr_t)dst);
    setup();
    rx=(desc2d){OWNER|EOF_BIT|(1u<<29)|(w<<14)|h,(3u<<28)|(pw<<14)|ph,
               (x<<14)|y,(uint32_t)(uintptr_t)dst,0,0};
    FENCE();
    volatile dma2d_in_chn_reg_t *c=&DMA2D.in_channel[CH];
    c->in_link_addr.inlink_addr_chn=(uint32_t)(uintptr_t)&rx;
    c->in_link_conf.inlink_start_chn=1;
    PPA.blend_trans_mode.blend_rst=1;
    PPA.blend_trans_mode.blend_rst=0;
    uint32_t argb=myy_ppa_argb_from_rgb565(color);
    PPA.blend_fix_pixel.blend_tx_fix_pixel=argb;
    PPA.blend_color_mode.blend_tx_cm=2; /* RGB565 */
    esp_rom_printf("MYYK PPA %s COLOR expected=%04x fix=%08x mode=%u\n",
                   name,(unsigned)color,(unsigned)PPA.blend_fix_pixel.blend_tx_fix_pixel,
                   (unsigned)PPA.blend_color_mode.blend_tx_cm);
    PPA.blend_tx_size.blend_hb=w;
    PPA.blend_tx_size.blend_vb=h;
    PPA.blend_trans_mode.blend_bypass=0;
    PPA.blend_trans_mode.blend_fix_pixel_fill_en=1;
    PPA.blend_trans_mode.blend_en=1;
    uint32_t t=cycles(),r=0,pr=0;
    PPA.blend_trans_mode.blend_trans_mode_update=1;
    bool done=false;
    do{
        FENCE();
        r=c->in_int_raw.val;pr=PPA.int_raw.val;
        if((r&0x3ffcu)||(pr&0xcu)||(DMA2D.axi_err.val&0xfffu))break;
        if((r&2u)&&(pr&2u)&&c->in_link_conf.inlink_park_chn&&
           c->in_state.in_state_chn==0&&c->in_state.in_reset_avail_chn&&
           myy_d2_queues_empty(DMA2D.axi_err.val)&&!(rx.word0&OWNER)){done=true;break;}
    }while((uint32_t)(cycles()-t)<LIMIT);
    uint32_t elapsed=cycles()-t;
    uint32_t w0=rx.word0,eofaddr=c->in_suc_eof_des_addr.val;
    uint32_t axi=DMA2D.axi_err.val,blend=PPA.blend_st.val;
    bool desc_ok=!(w0&(OWNER|ERR_EOF))&&(w0&EOF_BIT)&&
        myy_d2_queues_empty(axi)&&
        eofaddr==(uint32_t)(uintptr_t)&rx;
    esp_rom_printf("MYYK PPA %s RAW=%08x/%08x AXI=%08x\n",name,pr,r,axi);
    esp_rom_printf("MYYK PPA DESC=%08x EOF=%08x EXPECT=%08x\n",w0,eofaddr,(unsigned)(uintptr_t)&rx);
    if(!done||!desc_ok){
        esp_rom_printf("MYYK PPA %s FAIL PARK=%u FSM=%u BLEND=%08x\n",name,
                       c->in_link_conf.inlink_park_chn,c->in_state.in_state_chn,blend);
        return false;
    }
    FENCE();
    myy_rwdt_feed();
    if(ext)esp_rom_printf("MYYK PPA %s POST_CACHE BEGIN addr=%08x bytes=%u AXI=%08x\n",name,(unsigned)(uintptr_t)allocation,bytes,axi);
    if(ext&&!boot_cache_sync(allocation,bytes,CACHE_INVALIDATE_ENA)){
        reset_engines();esp_rom_printf("MYYK PPA %s POST CACHE FAIL\n",name);return false;
    }
    if(ext)esp_rom_printf("MYYK PPA %s POST_CACHE PASS VERIFY BEGIN\n",name);
    unsigned errors=0,guards=0,first=count;
    for(unsigned j=0;j<ph;j++){
      for(unsigned i=0;i<pw;i++){
        unsigned k=j*pw+i;
        uint16_t expected=(i>=x&&i-x<w&&j>=y&&j-y<h)?color:(uint16_t)~color;
        if(dst[k]!=expected){if(first==count)first=k;errors++;}
      }
      if((j&7u)==7u)myy_rwdt_feed();
      if(ext&&(j&127u)==127u)esp_rom_printf("MYYK PPA %s VERIFY ROWS=%u/%u ERR=%u\n",name,j+1,ph,errors);
    }
    for(unsigned i=0;i<GUARD;i++){
        if(allocation[i]!=(uint16_t)~color)guards++;
        if(dst[count+i]!=(uint16_t)~color)guards++;
    }
    esp_rom_printf("MYYK PPA %s PIXELS=%u CYCLES=%u ERR=%u GUARD=%u\n",
                   name,w*h,elapsed,errors,guards);
    if(errors){
        unsigned i=first%pw,j=first/pw;
        uint16_t expected=(i>=x&&i-x<w&&j>=y&&j-y<h)?color:(uint16_t)~color;
        esp_rom_printf("MYYK PPA FIRST BAD index=%u actual=%04x expected=%04x\n",
                       first,(unsigned)dst[first],(unsigned)expected);
    }
    reset_engines();
    if(!errors&&!guards)myy_rwdt_feed();
    return !errors&&!guards;
}

/* Early boot, exclusive PPA. Separate buffers and descriptors for both TX
 * streams. All descriptor objects have their own cache line in internal RAM. */
static _Alignas(64) volatile desc2d tx0,tx1;
static _Alignas(128) uint16_t bg_small[64*32+2*GUARD],fg_small[64*32+2*GUARD];
static EXTERNAL _Alignas(128) uint16_t bg_big[W*H+2*GUARD],fg_big[W*H+2*GUARD];
#define SENTINEL 0x1234u
static desc2d descriptor(uint16_t *buf,unsigned pw,unsigned ph,unsigned x,unsigned y,
                         unsigned w,unsigned h){
    return (desc2d){OWNER|EOF_BIT|(1u<<29)|(w<<14)|h,(3u<<28)|(pw<<14)|ph,
                    (x<<14)|y,(uint32_t)(uintptr_t)buf,0,0};
}
/* Fresh-boot exclusive engine: conservative dual-read bring-up profiles.
 * Selection is only accepted after full pixel/guard validation. */
typedef struct {unsigned bg,fg,burst; bool desc_burst; unsigned gap;} read_profile;
static const read_profile profiles[]={
    {0,1,4,true,0},
};
static unsigned profile_id;
static bool retry_safe;
static bool channel_reset(bool tx,unsigned ch){
    uint32_t t=cycles();
    if(tx){
        volatile dma2d_out_chn_reg_t *c=&DMA2D.out_channel[ch];
        c->out_conf0.out_cmd_disable_chn=1;
        FENCE();
        while(!c->out_state.out_reset_avail_chn){
            if((uint32_t)(cycles()-t)>LIMIT)return false;
        }
        c->out_conf0.out_rst_chn=1; FENCE();
        c->out_conf0.out_rst_chn=0;
        c->out_conf0.out_cmd_disable_chn=0;
    }else{
        volatile dma2d_in_chn_reg_t *c=&DMA2D.in_channel[ch];
        c->in_conf0.in_cmd_disable_chn=1;
        FENCE();
        while(!c->in_state.in_reset_avail_chn){
            if((uint32_t)(cycles()-t)>LIMIT)return false;
        }
        c->in_conf0.in_rst_chn=1; FENCE();
        c->in_conf0.in_rst_chn=0;
        c->in_conf0.in_cmd_disable_chn=0;
    }
    FENCE();return true;
}
static bool prepare_reads(const read_profile *p,bool srm){
    if(!channel_reset(true,p->bg)||(!srm&&!channel_reset(true,p->fg))||
       !channel_reset(false,CH)){
        esp_rom_printf("MYYK PPA CHANNEL RESET TIMEOUT\n");return false;
    }
    for(unsigned ch=0;ch<4;ch++)
        if(ch!=p->bg&&(srm||ch!=p->fg))DMA2D.out_channel[ch].out_peri_sel.out_peri_sel_chn=7;
    for(unsigned ch=0;ch<3;ch++)
        if(ch!=CH)DMA2D.in_channel[ch].in_peri_sel.in_peri_sel_chn=7;
    /* SDK leaves address windows at reset defaults. All buffers here are statically bounded. */
    DMA2D.intr_mem_start_addr.val=0;
    DMA2D.intr_mem_end_addr.val=0xffffffffu;
    DMA2D.extr_mem_start_addr.val=0;
    DMA2D.extr_mem_end_addr.val=0xffffffffu;
    /* Restore RX settings after reset, match TX descriptor read policy. */
    volatile dma2d_in_chn_reg_t *c=&DMA2D.in_channel[CH];
    c->in_conf0.in_check_owner_chn=0;
    c->in_conf0.in_macro_block_size_chn=3;
    c->in_conf0.in_mem_burst_length_chn=p->burst;
    c->in_conf0.in_page_bound_en_chn=1;
    c->in_conf0.indscr_burst_en_chn=p->desc_burst;
    c->in_conf0.in_dscr_port_en_chn=srm;
    c->in_conf0.in_mem_trans_en_chn=0;
    c->in_conf0.in_reorder_en_chn=0;
    c->in_link_conf.inlink_auto_ret_chn=0;
    c->in_peri_sel.in_peri_sel_chn=srm?SOC_DMA2D_TRIG_PERIPH_PPA_SRM_RX:SOC_DMA2D_TRIG_PERIPH_PPA_BLEND_RX;
    c->in_int_clr.val=0x3fff;
    FENCE();return true;
}
static void tx_setup(unsigned ch,unsigned trigger,volatile desc2d *d,bool srm,
                     const read_profile *p){
    volatile dma2d_out_chn_reg_t *c=&DMA2D.out_channel[ch];
    c->out_int_ena.val=0;
    c->out_int_clr.val=0x1fff;
    c->out_peri_sel.out_peri_sel_chn=trigger;
    c->out_conf0.out_auto_wrback_chn=0; /* SDK default: TX descriptor is not written back */
    c->out_conf0.out_reorder_en_chn=0;
    c->out_color_convert.out_color_input_sel_chn=7;
    c->out_color_convert.out_color_3b_proc_en_chn=0;
    c->out_color_convert.out_color_output_sel_chn=2;
    c->out_conf0.out_eof_mode_chn=1;
    c->out_conf0.out_check_owner_chn=0;
    c->out_conf0.out_mem_burst_length_chn=p->burst;
    c->out_conf0.out_macro_block_size_chn=3;
    c->out_conf0.out_page_bound_en_chn=1;
    c->out_conf0.outdscr_burst_en_chn=p->desc_burst;
    c->out_conf0.out_dscr_port_en_chn=srm;
    if(srm){
        c->out_dscr_port_blk.out_dscr_port_blk_h_chn=34;
        c->out_dscr_port_blk.out_dscr_port_blk_v_chn=34;
    }
    c->out_link_addr.outlink_addr_chn=(uint32_t)(uintptr_t)d;
}
static bool tx_done(unsigned ch,volatile desc2d *d){
    volatile dma2d_out_chn_reg_t *c=&DMA2D.out_channel[ch];
    return (c->out_int_raw.val&8u)&&c->out_link_conf.outlink_park_chn&&
           c->out_state.out_state_chn==0&&c->out_state.out_reset_avail_chn&&(d->word0&OWNER)&&
           !(d->word0&ERR_EOF)&&(d->word0&EOF_BIT)&&
           c->out_eof_des_addr.val==(uint32_t)(uintptr_t)d;
}
static bool wait_graphics(bool srm,const char *name,unsigned w,unsigned h,uint32_t t,const read_profile *p){
    volatile dma2d_in_chn_reg_t *c=&DMA2D.in_channel[CH];
    bool done=false;
    uint32_t pr=0,r=0,a=0,b=0;
    do{
        FENCE();
        pr=PPA.int_raw.val;r=c->in_int_raw.val;
        a=DMA2D.out_channel[p->bg].out_int_raw.val;
        b=srm?0:DMA2D.out_channel[p->fg].out_int_raw.val;
        if((pr&12u)||(r&0x3ffcu)||((a|b)&0x1ff4u)||myy_d2_response_fault(DMA2D.axi_err.val))break;
        if((pr&(srm?1u:2u))&&(r&2u)&&c->in_link_conf.inlink_park_chn&&
           c->in_state.in_state_chn==0&&c->in_state.in_reset_avail_chn&&
           myy_d2_queues_empty(DMA2D.axi_err.val)&&!(rx.word0&OWNER)&&
           tx_done(p->bg,&tx0)&&(srm||tx_done(p->fg,&tx1))){done=true;break;}
    }while((uint32_t)(cycles()-t)<LIMIT);
    FENCE();
    uint32_t elapsed=cycles()-t,word=rx.word0;
    uint32_t axi=DMA2D.axi_err.val;
    pr=PPA.int_raw.val;r=c->in_int_raw.val;
    a=DMA2D.out_channel[p->bg].out_int_raw.val;
    b=srm?0:DMA2D.out_channel[p->fg].out_int_raw.val;
    if((pr&12u)||(r&0x3ffcu)||((a|b)&0x1ff4u)||myy_d2_response_fault(axi)||!myy_d2_queues_empty(axi))done=false;
    bool desc=!(word&(OWNER|ERR_EOF))&&(word&EOF_BIT)&&
         (word&0x3fffu)==h&&((word>>14)&0x3fffu)==w&&
         c->in_suc_eof_des_addr.val==(uint32_t)(uintptr_t)&rx;
    esp_rom_printf("MYYK PPA %s CYCLES=%u RAW=%08x/%08x/%08x/%08x\n",name,elapsed,pr,r,a,b);
    esp_rom_printf("MYYK PPA RX=%08x TX=%08x/%08x AXI=%08x\n",word,tx0.word0,srm?0:tx1.word0,axi);
    if(myy_d2_rid(axi))esp_rom_printf("MYYK PPA RID WARNING count=%u\n",myy_d2_rid(axi));
    if(!done||!desc){
        esp_rom_printf("MYYK PPA %s COMPLETION FAIL done=%u desc=%u\n",name,(unsigned)done,(unsigned)desc);
        volatile dma2d_out_chn_reg_t *bg=&DMA2D.out_channel[p->bg],*fg=&DMA2D.out_channel[p->fg];
        esp_rom_printf("MYYK PPA PARK RX=%u TX=%u/%u EOF=%08x\n",c->in_link_conf.inlink_park_chn,
            bg->out_link_conf.outlink_park_chn,fg->out_link_conf.outlink_park_chn,c->in_suc_eof_des_addr.val);
        esp_rom_printf("MYYK PPA AXI RID=%u RRESP=%u WRESP=%u\n",DMA2D.axi_err.rid_err_cnt,
            DMA2D.axi_err.rresp_err_cnt,DMA2D.axi_err.wresp_err_cnt);
        esp_rom_printf("MYYK PPA STATE RX=%08x TX=%08x/%08x\n",c->in_state.val,bg->out_state.val,fg->out_state.val);
        esp_rom_printf("MYYK PPA DESC ADDR RX=%08x TX=%08x/%08x\n",(unsigned)(uintptr_t)&rx,
            (unsigned)(uintptr_t)&tx0,(unsigned)(uintptr_t)&tx1);
        esp_rom_printf("MYYK PPA TX EOF=%08x/%08x RXERR=%08x\n",bg->out_eof_des_addr.val,fg->out_eof_des_addr.val,c->in_err_eof_des_addr.val);
        /* No profile retry unless all participating channels are parked and
         * safe to reset, and AXI command queues are empty. Never accept errors. */
        retry_safe=c->in_link_conf.inlink_park_chn&&c->in_state.in_reset_avail_chn&&
            bg->out_link_conf.outlink_park_chn&&bg->out_state.out_reset_avail_chn&&
            (srm||(fg->out_link_conf.outlink_park_chn&&fg->out_state.out_reset_avail_chn))&&
            !DMA2D.axi_err.rd_fifo_cnt&&!DMA2D.axi_err.rd_bak_fifo_cnt&&
            !DMA2D.axi_err.wr_fifo_cnt&&!DMA2D.axi_err.wr_bak_fifo_cnt;
        esp_rom_printf("MYYK PPA RETRY SAFE=%u\n",(unsigned)retry_safe);
        return false;
    }
    FENCE();myy_rwdt_feed();return true;
}
static void init_buffer(uint16_t *a,unsigned count){
    for(unsigned i=0;i<count+2*GUARD;i++){a[i]=SENTINEL;if((i&4095u)==4095u)myy_rwdt_feed();}
}
static bool sync_buffer(uint16_t *a,unsigned count,bool ext,uint32_t op){
    return !ext||boot_cache_sync(a,(count+2*GUARD)*2u,op);
}
static unsigned guard_errors(const uint16_t *a,unsigned count){
    unsigned e=0;
    for(unsigned i=0;i<GUARD;i++)e+=(a[i]!=SENTINEL)+(a[count+GUARD+i]!=SENTINEL);
    return e;
}
static uint16_t pattern(unsigned i,unsigned seed){
    return (uint16_t)((i*73u+(i>>5)*193u+seed)&0xffffu);
}

static unsigned delta(unsigned a,unsigned b){return a>b?a-b:b-a;}
static bool blend_pixel_ok(uint16_t actual,uint16_t bg,uint16_t fg,unsigned alpha){
    if(alpha==0)return actual==bg;
    if(alpha==255)return actual==fg;
    uint32_t b=myy_ppa_argb_from_rgb565(bg),f=myy_ppa_argb_from_rgb565(fg);
    unsigned r=((((b>>16)&255u)*(255-alpha)+((f>>16)&255u)*alpha+127)/255)>>3;
    unsigned g=((((b>>8)&255u)*(255-alpha)+((f>>8)&255u)*alpha+127)/255)>>2;
    unsigned bl=(((b&255u)*(255-alpha)+(f&255u)*alpha+127)/255)>>3;
    return delta(actual>>11,r)<=1&&delta((actual>>5)&63u,g)<=1&&delta(actual&31u,bl)<=1;
}
static bool blend_case(bool ext,unsigned pw,unsigned ph,unsigned x,unsigned y,
                       unsigned w,unsigned h,unsigned alpha,const char *name){
    uint16_t *ba=ext?bg_big:bg_small,*fa=ext?fg_big:fg_small,*oa=ext?big:small;
    unsigned n=pw*ph;
    init_buffer(ba,n);init_buffer(fa,n);init_buffer(oa,n);
    uint16_t *b=ba+GUARD,*f=fa+GUARD,*o=oa+GUARD;
    for(unsigned i=0;i<n;i++){b[i]=pattern(i,0x21a3);f[i]=pattern(i,0xd52b);if((i&4095u)==4095u)myy_rwdt_feed();}
    if(!sync_buffer(ba,n,ext,CACHE_WRITEBACK_INVALIDATE_ENA)||
       !sync_buffer(fa,n,ext,CACHE_WRITEBACK_INVALIDATE_ENA)||
       !sync_buffer(oa,n,ext,CACHE_WRITEBACK_INVALIDATE_ENA))return false;
    retry_safe=false;
    const read_profile *p=&profiles[profile_id];
    setup();
    if(!prepare_reads(p,false))return false;
    rx=descriptor(o,pw,ph,x,y,w,h);
    tx0=descriptor(b,pw,ph,x,y,w,h);
    tx1=descriptor(f,pw,ph,x,y,w,h);
    tx_setup(p->bg,SOC_DMA2D_TRIG_PERIPH_PPA_BLEND_BG_TX,&tx0,false,p);
    tx_setup(p->fg,SOC_DMA2D_TRIG_PERIPH_PPA_BLEND_FG_TX,&tx1,false,p);
    DMA2D.in_channel[CH].in_link_addr.inlink_addr_chn=(uint32_t)(uintptr_t)&rx;
    PPA.blend_trans_mode.blend_rst=1;PPA.blend_trans_mode.blend_rst=0;
    PPA.blend_color_mode.val=0x222;
    PPA.blend_fix_alpha.blend0_rx_alpha_mod=1;
    PPA.blend_fix_alpha.blend0_rx_fix_alpha=255;
    PPA.blend_fix_alpha.blend1_rx_alpha_mod=1;
    PPA.blend_fix_alpha.blend1_rx_fix_alpha=alpha;
    PPA.ck_bg_low.val=0xffffff;PPA.ck_bg_high.val=0;
    PPA.ck_fg_low.val=0xffffff;PPA.ck_fg_high.val=0;
    PPA.blend_tx_size.blend_hb=w;PPA.blend_tx_size.blend_vb=h;
    esp_rom_printf("MYYK PPA %s START alpha=%u\n",name,alpha);
    esp_rom_printf("MYYK PPA PROFILE=%u TX=%u/%u BURST=%u DB=%u GAP=%u\n",
        profile_id,p->bg,p->fg,8u<<p->burst,(unsigned)p->desc_burst,p->gap);
    esp_rom_printf("MYYK PPA PRE AXI=%08x CONF=%08x/%08x/%08x\n",
        DMA2D.axi_err.val,DMA2D.in_channel[CH].in_conf0.val,
        DMA2D.out_channel[p->bg].out_conf0.val,DMA2D.out_channel[p->fg].out_conf0.val);
    FENCE();
    DMA2D.out_channel[p->bg].out_link_conf.outlink_start_chn=1;
    DMA2D.out_channel[p->fg].out_link_conf.outlink_start_chn=1;
    DMA2D.in_channel[CH].in_link_conf.inlink_start_chn=1;
    FENCE();
    PPA.blend_trans_mode.blend_bypass=0;
    PPA.blend_trans_mode.blend_fix_pixel_fill_en=0;
    PPA.blend_trans_mode.blend_en=1;
    uint32_t t=cycles();PPA.blend_trans_mode.blend_trans_mode_update=1;
    if(!wait_graphics(false,name,w,h,t,p))return false;
    if(!sync_buffer(oa,n,ext,CACHE_INVALIDATE_ENA)||
       !sync_buffer(ba,n,ext,CACHE_INVALIDATE_ENA)||
       !sync_buffer(fa,n,ext,CACHE_INVALIDATE_ENA)){reset_engines();return false;}
    unsigned err=0,outside=0,source=0,first=n;
    for(unsigned i=0;i<n;i++){
        unsigned xx=i%pw,yy=i/pw;
        uint16_t be=pattern(i,0x21a3),fe=pattern(i,0xd52b);
        source+=(b[i]!=be)+(f[i]!=fe);
        if(xx>=x&&xx-x<w&&yy>=y&&yy-y<h){
            if(!blend_pixel_ok(o[i],be,fe,alpha)){err++;if(first==n)first=i;}
        }else outside+=o[i]!=SENTINEL;
        if((i&4095u)==4095u)myy_rwdt_feed();
    }
    unsigned guards=guard_errors(oa,n)+guard_errors(ba,n)+guard_errors(fa,n);
    esp_rom_printf("MYYK PPA %s PIXELS=%u ERR=%u OUTSIDE=%u SOURCE=%u GUARD=%u\n",name,w*h,err,outside,source,guards);
    if(first!=n)esp_rom_printf("MYYK PPA BAD i=%u out=%04x bg=%04x fg=%04x\n",first,(unsigned)o[first],(unsigned)b[first],(unsigned)f[first]);
    reset_engines();if(!err&&!outside&&!source&&!guards)myy_rwdt_feed();return !err&&!outside&&!source&&!guards;
}
/* SRM: identity with patterned input; up/down-scale uniform color checks
 * geometry, completion, and all output pixels without assuming an undocumented
 * interpolator rounding rule. Nonuniform scaling remains a later test. */
static bool scale_case(unsigned iw,unsigned ih,unsigned ow,unsigned oh,
                       unsigned integer,unsigned fraction,bool patterned,const char *name){
    unsigned ni=iw*ih,no=ow*oh;
    init_buffer(bg_big,ni);init_buffer(big,no);
    uint16_t *in=bg_big+GUARD,*out=big+GUARD;
    for(unsigned i=0;i<ni;i++)in[i]=patterned?pattern(i,0x21a3):0x4b96;
    if(!sync_buffer(bg_big,ni,true,CACHE_WRITEBACK_INVALIDATE_ENA)||
       !sync_buffer(big,no,true,CACHE_WRITEBACK_INVALIDATE_ENA))return false;
    retry_safe=false;
    const read_profile *p=&profiles[profile_id];
    setup();
    if(!prepare_reads(p,true))return false;
    PPA.srm_scal_rotate.scal_rotate_rst=1;PPA.srm_scal_rotate.scal_rotate_rst=0;
    PPA.srm_byte_order.srm_bk_size_sel=0; /* 32x32, 34x34 input halo */
    PPA.srm_color_mode.val=0x22;
    PPA.srm_scal_rotate.srm_scal_x_int=integer;
    PPA.srm_scal_rotate.srm_scal_y_int=integer;
    PPA.srm_scal_rotate.srm_scal_x_frag=fraction;
    PPA.srm_scal_rotate.srm_scal_y_frag=fraction;
    tx0=descriptor(in,iw,ih,0,0,iw,ih);
    rx=descriptor(out,ow,oh,0,0,2,2); /* SRM writes back output geometry */
    tx_setup(p->bg,SOC_DMA2D_TRIG_PERIPH_PPA_SRM_TX,&tx0,true,p);
    DMA2D.in_channel[CH].in_link_addr.inlink_addr_chn=(uint32_t)(uintptr_t)&rx;
    FENCE();
    DMA2D.out_channel[p->bg].out_link_conf.outlink_start_chn=1;
    DMA2D.in_channel[CH].in_link_conf.inlink_start_chn=1;
    esp_rom_printf("MYYK PPA %s START %ux%u -> %ux%u\n",name,iw,ih,ow,oh);
    uint32_t t=cycles();PPA.srm_scal_rotate.scal_rotate_start=1;
    if(!wait_graphics(true,name,ow,oh,t,p))return false;
    if(!sync_buffer(big,no,true,CACHE_INVALIDATE_ENA)||
       !sync_buffer(bg_big,ni,true,CACHE_INVALIDATE_ENA)){reset_engines();return false;}
    unsigned err=0,source=0,first=no;
    for(unsigned i=0;i<no;i++){
        uint16_t expected=patterned?pattern(i,0x21a3):0x4b96;
        if(out[i]!=expected){err++;if(first==no)first=i;}
    }
    for(unsigned i=0;i<ni;i++)source+=in[i]!=(patterned?pattern(i,0x21a3):0x4b96);
    unsigned guards=guard_errors(bg_big,ni)+guard_errors(big,no);
    esp_rom_printf("MYYK PPA %s PIXELS=%u ERR=%u SOURCE=%u GUARD=%u\n",name,no,err,source,guards);
    if(first!=no)esp_rom_printf("MYYK PPA BAD i=%u out=%04x expected=%04x\n",first,(unsigned)out[first],
        (unsigned)(patterned?pattern(first,0x21a3):0x4b96));
    reset_engines();return !err&&!source&&!guards;
}

/* Separate cold cache qualification: 115x115 RGB888 blur samples, edge padded
 * to 128x128 ARGB8888, scaled 4x. Only the original 460x460 crop is relevant.
 * Never writes the active display cache. Return -1 for unsafe hardware fault,
 * 0 for safe failure/mismatch, 1 for fully verified exact candidate. */
#define GL_SRC 128u
#define GL_DST 512u
#define GL_GUARD 32u
#define GL_SENT 0xa55a39c7u
static EXTERNAL _Alignas(128) uint32_t gl_src[GL_SRC*GL_SRC+2*GL_GUARD];
static EXTERNAL _Alignas(128) uint32_t gl_dst[GL_DST*GL_DST+2*GL_GUARD];
static uint32_t glass_argb(const mg_rgb *low,unsigned x,unsigned y){
    mg_rgb c=low[(y<115?y:114)*115+(x<115?x:114)];
    return 0xff000000u|((uint32_t)c.r<<16)|((uint32_t)c.g<<8)|c.b;
}
int myy_s31_ppa_glass_check(const mg_rgb *low,const uint16_t *exact){
    uint32_t begin=cycles(),*in=gl_src+GL_GUARD,*out=gl_dst+GL_GUARD;
    for(unsigned i=0;i<GL_GUARD;i++){
        gl_src[i]=gl_src[GL_GUARD+GL_SRC*GL_SRC+i]=GL_SENT;
        gl_dst[i]=gl_dst[GL_GUARD+GL_DST*GL_DST+i]=GL_SENT;
    }
    for(unsigned y=0;y<GL_SRC;y++)for(unsigned x=0;x<GL_SRC;x++)in[y*GL_SRC+x]=glass_argb(low,x,y);
    for(unsigned i=0;i<GL_DST*GL_DST;i++)out[i]=GL_SENT;
    if(!myy_s31_cache_sync(gl_src,sizeof(gl_src),CACHE_WRITEBACK_INVALIDATE_ENA)||
       !myy_s31_cache_sync(gl_dst,sizeof(gl_dst),CACHE_WRITEBACK_INVALIDATE_ENA))return -1;
    const read_profile *p=&profiles[0];retry_safe=false;
    setup();if(!prepare_reads(p,true))return -1;
    PPA.srm_scal_rotate.scal_rotate_rst=1;PPA.srm_scal_rotate.scal_rotate_rst=0;
    PPA.srm_byte_order.srm_bk_size_sel=0;
    PPA.srm_color_mode.val=0; /* ARGB8888 -> ARGB8888 */
    PPA.srm_scal_rotate.srm_scal_x_int=4;PPA.srm_scal_rotate.srm_scal_y_int=4;
    PPA.srm_scal_rotate.srm_scal_x_frag=0;PPA.srm_scal_rotate.srm_scal_y_frag=0;
    tx0=descriptor((uint16_t*)in,GL_SRC,GL_SRC,0,0,GL_SRC,GL_SRC);
    rx=descriptor((uint16_t*)out,GL_DST,GL_DST,0,0,2,2);
    tx0.word1=(tx0.word1&0x0fffffffu)|(5u<<28); /* four bytes per pixel */
    rx.word1=(rx.word1&0x0fffffffu)|(5u<<28);
    tx_setup(p->bg,SOC_DMA2D_TRIG_PERIPH_PPA_SRM_TX,&tx0,true,p);
    DMA2D.in_channel[CH].in_link_addr.inlink_addr_chn=(uint32_t)(uintptr_t)&rx;
    FENCE();DMA2D.out_channel[p->bg].out_link_conf.outlink_start_chn=1;
    DMA2D.in_channel[CH].in_link_conf.inlink_start_chn=1;
    uint32_t t=cycles();PPA.srm_scal_rotate.scal_rotate_start=1;
    if(!wait_graphics(true,"GLASS-SRM4X",GL_DST,GL_DST,t,p)){
        if(!retry_safe)return -1;
        reset_engines();return 0;
    }
    uint32_t hw=cycles()-t;
    if(!myy_s31_cache_sync(gl_src,sizeof(gl_src),CACHE_INVALIDATE_ENA)||
       !myy_s31_cache_sync(gl_dst,sizeof(gl_dst),CACHE_INVALIDATE_ENA)){reset_engines();return -1;}
    unsigned guard=0,srcerr=0,err=0,max_delta=0;
    for(unsigned i=0;i<GL_GUARD;i++)guard+=(gl_src[i]!=GL_SENT)+(gl_dst[i]!=GL_SENT)+
        (gl_src[GL_GUARD+GL_SRC*GL_SRC+i]!=GL_SENT)+(gl_dst[GL_GUARD+GL_DST*GL_DST+i]!=GL_SENT);
    for(unsigned y=0;y<GL_SRC;y++)for(unsigned x=0;x<GL_SRC;x++)srcerr+=in[y*GL_SRC+x]!=glass_argb(low,x,y);
    for(unsigned y=0;y<460;y++)for(unsigned x=0;x<460;x++){
        uint32_t c=out[y*GL_DST+x];
        uint16_t a=mg_glass_tint_pixel((mg_rgb){(uint8_t)(c>>16),(uint8_t)(c>>8),(uint8_t)c},0xbdf7,48);
        uint16_t b=exact[y*460+x];err+=a!=b;
        unsigned d=delta(a>>11,b>>11);if(d>max_delta)max_delta=d;
        d=delta((a>>5)&63,(b>>5)&63);if(d>max_delta)max_delta=d;
        d=delta(a&31,b&31);if(d>max_delta)max_delta=d;
    }
    reset_engines();
    esp_rom_printf("MYYK GLASS PPA CHECK pixels=211600 hw_cycles=%u total_cycles=%u diff=%u max_channel_delta=%u source=%u guard=%u\n",
        hw,cycles()-begin,err,max_delta,srcerr,guard);
    if(guard||srcerr)return -1;
    return err?0:1;
}

bool myy_s31_ppa_probe(void){
    esp_rom_printf("MYYK PPA START RGB565 RX channel=%u\n",CH);
    if(!fill_case(small,64,32,0,0,64,32,0xf81f,false,"SRAM-FULL"))return false;
    if(!fill_case(small,64,32,0,0,64,32,0xf800,false,"SRAM-RED"))return false;
    if(!fill_case(small,64,32,0,0,64,32,0x07e0,false,"SRAM-GREEN"))return false;
    if(!fill_case(small,64,32,0,0,64,32,0x001f,false,"SRAM-BLUE"))return false;
    if(!fill_case(small,64,32,0,0,64,32,0x0000,false,"SRAM-BLACK"))return false;
    if(!fill_case(small,64,32,0,0,64,32,0xffff,false,"SRAM-WHITE"))return false;
    if(!fill_case(small,64,32,0,0,64,32,0x4b96,false,"SRAM-MIXED"))return false;
    if(!fill_case(big,W,H,0,0,W,H,0x07e0,true,"PSRAM-FULL"))return false;
    if(!fill_case(big,W,H,64,32,320,160,0x001f,true,"PSRAM-RECT"))return false;
    esp_rom_printf("MYYK S31 PPA FILL PASS\n");
    profile_id=0;
    if(!scale_case(64,64,64,64,1,0,true,"SRM-IDENTITY"))return false;
    esp_rom_printf("MYYK S31 PPA SRM IDENTITY PASS\n");
    if(!scale_case(64,64,128,128,2,0,false,"SRM-2X"))return false;
    if(!scale_case(128,128,64,64,0,8,false,"SRM-HALF"))return false;
    esp_rom_printf("MYYK S31 PPA SRM PASS\n");
    if(!blend_case(false,64,32,0,0,64,32,128,"BLEND-A128"))return false;
    if(!blend_case(false,64,32,0,0,64,32,0,"BLEND-A0"))return false;
    if(!blend_case(false,64,32,0,0,64,32,255,"BLEND-A255"))return false;
    if(!blend_case(true,W,H,64,32,320,160,128,"BLEND-PSRAM-RECT"))return false;
    if(!blend_case(true,W,H,0,0,W,H,128,"BLEND-PSRAM-FULL"))return false;
    esp_rom_printf("MYYK S31 PPA BLEND PASS\n");
    return true;
}
