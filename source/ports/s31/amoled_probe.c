/* Native SPI2 AXI-GDMA display bring-up for the existing AM200Q460460LK board.
 * No FreeRTOS, heap, high-level SPI or LCD driver. Exclusive bus ownership: Core0 at boot, then Core1 during interactive probe.
 * Reference: original MYYPlayer display.c/h, esp_lcd_qspi_amoled.c,
 * ESP-IDF v6.1 S31 spi_ll.h and LCD SPI transport.
 * Separate command/parameter (single lane) and pixel (quad lane) phases.
 * FIFO commands retained; async DMA strip transfer with exclusive early-boot ownership. */
#include <stdint.h>
#include <stdbool.h>
#include "soc/soc.h"
#include "soc/gpio_reg.h"
#include "soc/gpio_sig_map.h"
#include "soc/io_mux_reg.h"
#include "soc/hp_sys_clkrst_reg.h"
#include "soc/spi_reg.h"
#include "soc/axi_dma_reg.h"
#include "soc/cache_reg.h"
#include "amoled_dma_plan.h"
#include "input_schedule.h"
#include "idle_runtime.h"
#include "player_flash.h"
#include "release_identity.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define LCD_EXT EXT_RAM_BSS_ATTR
#else
#define LCD_EXT __attribute__((section(".ext_ram.bss.myy")))
#endif
extern bool myy_s31_cache_sync(void *,uint32_t,uint32_t);
#include "amoled_protocol.h"
extern int esp_rom_printf(const char*,...);
extern void esp_rom_delay_us(uint32_t);
#define H 2
#define PIN_RST 36u
#define PIN_CS 37u
#define PIN_VCI 44u
#define FENCE() __asm__ volatile("fence iorw,iorw":::"memory")
static inline uint32_t cycles(void){uint32_t v;__asm__ volatile("csrr %0,mcycle":"=r"(v));return v;}
static void pin_level(unsigned p,bool high){
    REG_WRITE(high?GPIO_OUT1_W1TS_REG:GPIO_OUT1_W1TC_REG,1u<<(p-32));
}
static void route(unsigned pin,uint32_t mux,unsigned signal,bool software_oe){
    REG_CLR_BIT(GPIO_PIN0_REG+4u*pin,GPIO_PIN36_PAD_DRIVER);
    REG_WRITE(GPIO_FUNC0_OUT_SEL_CFG_REG+4u*pin,signal|(software_oe?GPIO_FUNC36_OE_SEL:0u));
    REG_CLR_BIT(mux,MCU_SEL_M|FUN_PU|FUN_PD|FUN_DRV_M|SLP_SEL);
    REG_SET_BIT(mux,(PIN_FUNC_GPIO<<MCU_SEL_S)|(2u<<FUN_DRV_S));
    REG_WRITE(GPIO_ENABLE1_W1TS_REG,1u<<(pin-32));
}
static bool wait_clear(uint32_t bits){
    uint32_t t=cycles();
    while(REG_READ(SPI_CMD_REG(H))&bits){
        if((uint32_t)(cycles()-t)>6000000u)return false;
    }
    return true;
}
static unsigned transactions;
static bool transfer(const uint8_t *data,unsigned len,bool quad){
    if(!len||len>64||!wait_clear(SPI_USR|SPI_UPDATE))return false;
    /* SDK writes bytes in memory order into 32-bit FIFO words; MSB-first
       on each byte. Build words explicitly, avoiding unaligned reads. */
    for(unsigned i=0;i<len;i+=4){
        uint32_t w=0;
        for(unsigned j=0;j<4&&i+j<len;j++)w|=(uint32_t)data[i+j]<<(8*j);
        REG_WRITE(SPI_W0_REG(H)+i,w);
    }
    REG_WRITE(SPI_CTRL_REG(H),quad?SPI_FREAD_QUAD:0u);
    REG_WRITE(SPI_USER_REG(H),SPI_USR_MOSI|(quad?SPI_FWRITE_QUAD:0u));
    REG_WRITE(SPI_MS_DLEN_REG(H),len*8u-1u);
    REG_WRITE(SPI_DMA_INT_CLR_REG(H),SPI_TRANS_DONE_INT_CLR);
    FENCE();REG_SET_BIT(SPI_CMD_REG(H),SPI_UPDATE);
    if(!wait_clear(SPI_UPDATE))return false;
    REG_SET_BIT(SPI_CMD_REG(H),SPI_USR);
    if(!wait_clear(SPI_USR))return false;
    if(!(REG_READ(SPI_DMA_INT_RAW_REG(H))&SPI_TRANS_DONE_INT_RAW))return false;
    transactions++;return true;
}
static bool cmd(uint8_t c,const uint8_t *d,unsigned n){
    uint8_t hdr[4];myy_lcd_header(hdr,false,c);
    pin_level(PIN_CS,false);
    bool ok=transfer(hdr,4,false)&&(!n||transfer(d,n,false));
    pin_level(PIN_CS,true);return ok;
}
static bool val(uint8_t c,uint8_t v){return cmd(c,&v,1);}
static bool spi_init(void){
    const uint32_t reg=HP_SYS_CLKRST_GPSPI2_CTRL0_REG;
    REG_SET_BIT(reg,HP_SYS_CLKRST_REG_GPSPI2_SYS_CLK_EN|HP_SYS_CLKRST_REG_GPSPI2_APB_CLK_EN);
    REG_SET_BIT(reg,HP_SYS_CLKRST_REG_GPSPI2_RST_EN);
    REG_CLR_BIT(reg,HP_SYS_CLKRST_REG_GPSPI2_RST_EN);
    /* SDK LL: source 0 = XTAL, both pre-dividers encoded as div-1.
       XTAL 40 MHz / 1 / 1 / 2 = 20 MHz SCLK (nominal). */
    REG_CLR_BIT(reg,HP_SYS_CLKRST_REG_GPSPI2_CLK_SRC_SEL_M|
        HP_SYS_CLKRST_REG_GPSPI2_HS_CLK_DIV_NUM_M|HP_SYS_CLKRST_REG_GPSPI2_MST_CLK_DIV_NUM_M);
    REG_SET_BIT(reg,HP_SYS_CLKRST_REG_GPSPI2_HS_CLK_EN|HP_SYS_CLKRST_REG_GPSPI2_MST_CLK_EN);
    REG_WRITE(SPI_CLK_GATE_REG(H),SPI_CLK_EN|SPI_MST_CLK_ACTIVE);
    REG_WRITE(SPI_SLAVE_REG(H),0);REG_WRITE(SPI_USER_REG(H),0);
    REG_WRITE(SPI_USER1_REG(H),0);REG_WRITE(SPI_USER2_REG(H),0);
    REG_WRITE(SPI_CTRL_REG(H),0);
    REG_WRITE(SPI_MISC_REG(H),0x3fu); /* GPIO-controlled CS; mode 0 */
    REG_WRITE(SPI_CLOCK_REG(H),(1u<<SPI_CLKCNT_N_S)|(1u<<SPI_CLKCNT_L_S));
    REG_WRITE(SPI_DMA_INT_ENA_REG(H),0);
    REG_WRITE(SPI_DMA_CONF_REG(H),SPI_SLV_TX_SEG_TRANS_CLR_EN|SPI_SLV_RX_SEG_TRANS_CLR_EN);
    /* GPIO matrix uses data0=D, data1=Q, data2=WP, data3=HOLD. */
    route(38,IO_MUX_GPIO38_REG,SPI2_CK_PAD_OUT_IDX,false);
    route(39,IO_MUX_GPIO39_REG,SPI2_D_PAD_OUT_IDX,false);
    route(40,IO_MUX_GPIO40_REG,SPI2_Q_PAD_OUT_IDX,false);
    route(42,IO_MUX_GPIO42_REG,SPI2_WP_PAD_OUT_IDX,false);
    route(43,IO_MUX_GPIO43_REG,SPI2_HOLD_PAD_OUT_IDX,false);
    FENCE();
    esp_rom_printf("MYYK LCD SPI2 CLK=%08x RCC=%08x GATE=%08x\n",
        REG_READ(SPI_CLOCK_REG(H)),REG_READ(reg),REG_READ(SPI_CLK_GATE_REG(H)));
    return true;
}
typedef struct {uint8_t c,n,d[4];uint16_t delay_ms;} init_cmd;
static const init_cmd init[]={
    {0x36,1,{0},0},{0x3a,1,{0x55},0},
    {0xfe,1,{0},0},{0x11,0,{0},120},{0x35,1,{0},0},
    {0xfe,1,{0},0},{0xc4,1,{0x80},0},{0x53,1,{0x20},0},
    {0x63,1,{0xff},0},{0x2a,4,{0,0,1,0xbf},0},
    {0x2b,4,{0,0,1,0x6f},0},{0x51,1,{0},0},
    {0x29,0,{0},0},{0x58,1,{7},10}
};
static bool panel_init(void){
    /* Latch safe output levels before enabling pads. */
    pin_level(PIN_CS,true);pin_level(PIN_RST,false);pin_level(PIN_VCI,false);
    route(PIN_CS,IO_MUX_GPIO37_REG,SIG_GPIO_OUT_IDX,true);
    route(PIN_RST,IO_MUX_GPIO36_REG,SIG_GPIO_OUT_IDX,true);
    route(PIN_VCI,IO_MUX_GPIO44_REG,SIG_GPIO_OUT_IDX,true);
    esp_rom_delay_us(10000);pin_level(PIN_VCI,true);esp_rom_delay_us(120000);
    if(!spi_init())return false;
    pin_level(PIN_RST,false);esp_rom_delay_us(10000);
    pin_level(PIN_RST,true);esp_rom_delay_us(30000);
    for(unsigned i=0;i<sizeof(init)/sizeof(init[0]);i++){
        if(!cmd(init[i].c,init[i].d,init[i].n)){
            esp_rom_printf("MYYK LCD INIT FAIL cmd=%02x index=%u\n",init[i].c,i);return false;
        }
        if(init[i].delay_ms)esp_rom_delay_us(1000u*init[i].delay_ms);
    }
    return true;
}
static uint16_t pattern(unsigned x,unsigned y){
    /* Three primary bars in top half; white grid below; black background. */
    if(x>=32&&x<428&&y>=64&&y<210){
        if(x<164)return 0xf800;
        if(x<296)return 0x07e0;
        return 0x001f;
    }
    if(x>=32&&x<428&&y>=250&&y<396&&
       ((x-32)%66u<2u||(y-250)%36u<2u))return 0xffff;
    return 0;
}

/* The AXI engine is idle after the earlier GDMA regression. Only Core0
 * uses it here, before Core1 is released. No global reset during transfers.
 * SPI2 peripheral trigger = AXI 1 (SDK gdma_channel.h). Descriptors in SRAM,
 * wire-order payloads in 64-byte-aligned mapped PSRAM. */
typedef struct {uint32_t ctrl,buf,next,pad;} lcd_desc;
_Static_assert(sizeof(lcd_desc)==16,"AXI DMA descriptor stride");
#define LCD_OWNER (1u<<31)
#define LCD_EOF (1u<<30)
#define LCD_GUARD 0xa5u
#define LCD_SPI_ERR (SPI_DMA_OUTFIFO_EMPTY_ERR_INT_RAW|SPI_DMA_INFIFO_FULL_ERR_INT_RAW)
#define LCD_DMA_ERR (AXI_DMA_OUT_DSCR_ERR_CH0_INT_RAW|AXI_DMA_OUTFIFO_L1_OVF_CH0_INT_RAW|AXI_DMA_OUTFIFO_L1_UDF_CH0_INT_RAW|AXI_DMA_OUTFIFO_L2_OVF_CH0_INT_RAW|AXI_DMA_OUTFIFO_L2_UDF_CH0_INT_RAW|AXI_DMA_OUTFIFO_L3_OVF_CH0_INT_RAW|AXI_DMA_OUTFIFO_L3_UDF_CH0_INT_RAW)
typedef struct { _Alignas(64) uint8_t pre[64]; uint8_t wire[MYY_LCD_FRAME_ALLOC]; uint8_t post[64]; } lcd_frame;
_Static_assert(sizeof(lcd_frame)%64==0,"frame stride");
static LCD_EXT _Alignas(64) lcd_frame frames[2];
static LCD_EXT _Alignas(64) uint8_t rect_wire[6400];
static _Alignas(64) volatile lcd_desc descs[MYY_LCD_DESC_MAX];
static bool dma_active;
static unsigned dma_n;
static uint32_t dma_t;
static uint32_t dma_bytes, dma_strips, dma_busy_cycles, overlap_rows;
static uint32_t fail_spi,fail_dma,fail_link,fail_eof;
static void dma_module_init(void){
    const uint32_t r=HP_SYS_CLKRST_AXI_PDMA_CTRL0_REG;
    REG_SET_BIT(r,HP_SYS_CLKRST_REG_AXI_PDMA_SYS_CLK_EN);
    REG_SET_BIT(r,HP_SYS_CLKRST_REG_AXI_PDMA_RST_EN);
    REG_CLR_BIT(r,HP_SYS_CLKRST_REG_AXI_PDMA_RST_EN);
    REG_SET_BIT(AXI_DMA_MISC_CONF_REG,AXI_DMA_CLK_EN);
    REG_SET_BIT(AXI_DMA_MISC_CONF_REG,AXI_DMA_AXIM_RST_RD_INTER|AXI_DMA_AXIM_RST_WR_INTER);
    REG_CLR_BIT(AXI_DMA_MISC_CONF_REG,AXI_DMA_AXIM_RST_RD_INTER|AXI_DMA_AXIM_RST_WR_INTER);
    REG_WRITE(AXI_DMA_INTR_MEM_START_ADDR_REG,0x2f000000);
    REG_WRITE(AXI_DMA_INTR_MEM_END_ADDR_REG,0x2f07ffff);
    REG_WRITE(AXI_DMA_EXTR_MEM_START_ADDR_REG,0x40000000);
    REG_WRITE(AXI_DMA_EXTR_MEM_END_ADDR_REG,0x53ffffff);
    REG_WRITE(AXI_DMA_OUT_INT_ENA_CH0_REG,0);
    REG_WRITE(AXI_DMA_OUT_PERI_SEL_CH0_REG,1u);
    FENCE();
}
static void dma_channel_reset(void){
    REG_SET_BIT(AXI_DMA_OUT_CONF0_CH0_REG,AXI_DMA_OUT_RST_CH0);
    REG_CLR_BIT(AXI_DMA_OUT_CONF0_CH0_REG,AXI_DMA_OUT_RST_CH0);
    /* 32-byte data bursts accommodate the final 12 rows (11040 bytes).
       TX auto writeback intentionally off, as in SDK SPI driver. */
    REG_WRITE(AXI_DMA_OUT_CONF0_CH0_REG,AXI_DMA_OUT_EOF_MODE_CH0|
        AXI_DMA_OUT_ECC_AEC_EN_CH0|AXI_DMA_OUTDSCR_BURST_EN_CH0);
    REG_SET_FIELD(AXI_DMA_OUT_CONF0_CH0_REG,AXI_DMA_OUT_BURST_SIZE_SEL_CH0,2u);
    REG_SET_BIT(AXI_DMA_OUT_CONF1_CH0_REG,AXI_DMA_OUT_CHECK_OWNER_CH0);
    REG_WRITE(AXI_DMA_OUT_INT_CLR_CH0_REG,0x7ffu);
    FENCE();
}
static void dma_capture(void){
    fail_spi=REG_READ(SPI_DMA_INT_RAW_REG(H));
    fail_dma=REG_READ(AXI_DMA_OUT_INT_RAW_CH0_REG);
    fail_link=REG_READ(AXI_DMA_OUT_LINK1_CH0_REG);
    fail_eof=REG_READ(AXI_DMA_OUT_EOF_DES_ADDR_CH0_REG);
}
static void dma_abort(void){
    dma_capture();
    REG_SET_BIT(AXI_DMA_OUT_LINK1_CH0_REG,AXI_DMA_OUTLINK_STOP_CH0);
    /* Stop clocking the panel before resetting the only owned DMA engine.
       Buffers are never reused after an abort. */
    pin_level(PIN_CS,true);
    REG_SET_BIT(HP_SYS_CLKRST_GPSPI2_CTRL0_REG,HP_SYS_CLKRST_REG_GPSPI2_RST_EN);
    REG_SET_BIT(HP_SYS_CLKRST_AXI_PDMA_CTRL0_REG,HP_SYS_CLKRST_REG_AXI_PDMA_RST_EN);
    FENCE();dma_active=false;
}
static bool dma_begin(unsigned x,unsigned y,unsigned w,unsigned h,const uint8_t *wire,unsigned len){
    uint8_t col[4],row[4],hdr[4];
    if(dma_active||!wire||((uintptr_t)wire&31u)||((x|y|w|h)&1u)||
       !myy_lcd_window(x,y,w,h,col,row)||len!=w*h*2u||
       !myy_lcd_dma_count(len,&dma_n))return false;
    if(!wait_clear(SPI_USR|SPI_UPDATE))return false;
    REG_CLR_BIT(SPI_DMA_CONF_REG(H),SPI_DMA_TX_ENA);
    if(!cmd(0x2a,col,4)||!cmd(0x2b,row,4))return false;
    myy_lcd_header(hdr,true,0x2c);pin_level(PIN_CS,false);
    if(!transfer(hdr,4,false)){pin_level(PIN_CS,true);return false;}
    dma_channel_reset();
    unsigned offset=0;
    for(unsigned j=0;j<dma_n;j++){
        unsigned n=myy_lcd_dma_piece(len,offset);
        descs[j]=(lcd_desc){LCD_OWNER|(j+1==dma_n?LCD_EOF:0)|(n<<12)|n,
            (uint32_t)(uintptr_t)(wire+offset),
            j+1<dma_n?(uint32_t)(uintptr_t)&descs[j+1]:0,0};
        offset+=n;
    }
    FENCE();
    REG_SET_BIT(SPI_DMA_CONF_REG(H),SPI_DMA_AFIFO_RST);
    REG_CLR_BIT(SPI_DMA_CONF_REG(H),SPI_DMA_AFIFO_RST);
    REG_WRITE(SPI_DMA_INT_CLR_REG(H),SPI_TRANS_DONE_INT_CLR|SPI_DMA_OUTFIFO_EMPTY_ERR_INT_CLR|SPI_DMA_INFIFO_FULL_ERR_INT_CLR);
    REG_SET_BIT(SPI_DMA_CONF_REG(H),SPI_DMA_TX_ENA);
    REG_WRITE(SPI_CTRL_REG(H),SPI_FREAD_QUAD);
    REG_WRITE(SPI_USER_REG(H),SPI_USR_MOSI|SPI_FWRITE_QUAD);
    REG_WRITE(SPI_MS_DLEN_REG(H),len*8u-1u);
    REG_WRITE(AXI_DMA_OUT_LINK2_CH0_REG,(uint32_t)(uintptr_t)descs);
    FENCE();
    REG_SET_BIT(SPI_CMD_REG(H),SPI_UPDATE);
    if(!wait_clear(SPI_UPDATE)){dma_abort();return false;}
    dma_t=cycles();dma_active=true;
    REG_SET_BIT(AXI_DMA_OUT_LINK1_CH0_REG,AXI_DMA_OUTLINK_START_CH0);
    FENCE();REG_SET_BIT(SPI_CMD_REG(H),SPI_USR);
    dma_bytes+=len;
    return true;
}
/* Nonblocking poll: 0 busy, 1 complete, -1 fault. Do not reclaim source
 * on DMA EOF alone: SPI must have shifted out all bits and DMA must park. */
static int dma_poll(void){
    if(!dma_active)return -1;
    uint32_t sp=REG_READ(SPI_DMA_INT_RAW_REG(H)),dr=REG_READ(AXI_DMA_OUT_INT_RAW_CH0_REG);
    uint32_t link=REG_READ(AXI_DMA_OUT_LINK1_CH0_REG);
    if((sp&LCD_SPI_ERR)||(dr&LCD_DMA_ERR)||(uint32_t)(cycles()-dma_t)>30000000u){
        dma_abort();return -1;
    }
    if(!(sp&SPI_TRANS_DONE_INT_RAW)||(REG_READ(SPI_CMD_REG(H))&SPI_USR)||
       !(dr&AXI_DMA_OUT_TOTAL_EOF_CH0_INT_RAW)||!(link&AXI_DMA_OUTLINK_PARK_CH0))return 0;
    FENCE();
    if(REG_READ(AXI_DMA_OUT_EOF_DES_ADDR_CH0_REG)!=(uint32_t)(uintptr_t)&descs[dma_n-1]){
        dma_abort();return -1;
    }
    dma_busy_cycles+=cycles()-dma_t;dma_strips++;
    REG_CLR_BIT(SPI_DMA_CONF_REG(H),SPI_DMA_TX_ENA);
    pin_level(PIN_CS,true);dma_active=false;
    return 1;
}
static void frame_rows(lcd_frame *f,unsigned y,unsigned rows){
    for(unsigned j=y;j<y+rows;j++)
        for(unsigned x=0;x<MYY_LCD_W;x++)
            myy_lcd_rgb565(f->wire+(j*MYY_LCD_W+x)*2u,pattern(x,j));
}
static void guard_init(lcd_frame *f){
    for(unsigned i=0;i<64;i++){f->pre[i]=LCD_GUARD;f->post[i]=LCD_GUARD;}
    for(unsigned i=MYY_LCD_FRAME_BYTES;i<MYY_LCD_FRAME_ALLOC;i++)f->wire[i]=LCD_GUARD;
}
static unsigned frame_errors(const lcd_frame *f){
    unsigned err=0;
    for(unsigned i=0;i<64;i++)if(f->pre[i]!=LCD_GUARD||f->post[i]!=LCD_GUARD)err++;
    for(unsigned i=MYY_LCD_FRAME_BYTES;i<MYY_LCD_FRAME_ALLOC;i++)if(f->wire[i]!=LCD_GUARD)err++;
    for(unsigned y=0;y<MYY_LCD_H;y++)for(unsigned x=0;x<MYY_LCD_W;x++){
        unsigned i=(y*MYY_LCD_W+x)*2u;uint16_t c=pattern(x,y);
        if(f->wire[i]!=(uint8_t)(c>>8)||f->wire[i+1]!=(uint8_t)c)err++;
    }
    return err;
}
static bool dma_frame(lcd_frame *front,lcd_frame *back,unsigned mhz){
    unsigned back_y=0;
    if(!myy_s31_cache_sync(front,sizeof(*front),CACHE_WRITEBACK_ENA))return false;
    if(back)guard_init(back);
    dma_bytes=0;dma_strips=0;dma_busy_cycles=0;overlap_rows=0;
    uint32_t t=cycles();
    for(unsigned y=0;y<MYY_LCD_H;){
        unsigned rows=myy_lcd_strip_rows(y);
        if(!dma_begin(0,y,MYY_LCD_W,rows,front->wire+y*MYY_LCD_ROW_BYTES,rows*MYY_LCD_ROW_BYTES)){
            esp_rom_printf("MYYK LCD DMA BEGIN FAIL MHz=%u Y=%u\n",mhz,y);return false;
        }
        /* Build distinct back buffer in bounded row units while SPI owns
           the front. No cache maintenance or source writes during DMA. */
        int state=0;
        do{
            state=dma_poll();
            if(state==0&&back&&back_y<MYY_LCD_H){
                bool busy=(REG_READ(SPI_CMD_REG(H))&SPI_USR)!=0;
                frame_rows(back,back_y++,1);
                if(busy)overlap_rows++;
            }
        }while(state==0);
        if(state<0){esp_rom_printf("MYYK LCD DMA POLL FAIL MHz=%u Y=%u\n",mhz,y);return false;}
        y+=rows;
    }
    uint32_t elapsed=cycles()-t;
    if(back&&back_y<MYY_LCD_H)frame_rows(back,back_y,MYY_LCD_H-back_y);
    if(!myy_s31_cache_sync(front,sizeof(*front),CACHE_INVALIDATE_ENA))return false;
    unsigned err=frame_errors(front)+(back?frame_errors(back):0);
    esp_rom_printf("MYYK LCD DMA FULL MHz=%u BYTES=%u STRIPS=%u CYCLES=%u\n",mhz,dma_bytes,dma_strips,elapsed);
    esp_rom_printf("MYYK LCD DMA BUSY CYCLES=%u BACK ROWS WHILE BUSY=%u ERR=%u\n",dma_busy_cycles,overlap_rows,err);
    return !err&&dma_bytes==MYY_LCD_FRAME_BYTES&&dma_strips==MYY_LCD_STRIP_COUNT&&(!back||overlap_rows>0);
}
bool myy_s31_amoled_probe(void){
    esp_rom_printf("MYYK LCD DMA START 460x460 RGB565 SPI2 AXI-GDMA CH0 trigger=1\n");
    if(!panel_init())goto failed;
    esp_rom_printf("MYYK LCD INIT COMMANDS SENT\n");
    dma_module_init();
    guard_init(&frames[0]);frame_rows(&frames[0],0,MYY_LCD_H);
    if(!dma_frame(&frames[0],&frames[1],20))goto failed;
    if(!val(0x51,0x40))goto failed;
    esp_rom_printf("MYYK LCD DMA 20MHz PASS; switching to nominal 40MHz\n");
    /* Verified SDK encoding: bypass divider, source remains 40MHz XTAL. */
    REG_WRITE(SPI_CLOCK_REG(H),SPI_CLK_EQU_SYSCLK);
    if(!dma_frame(&frames[1],0,40))goto failed;
    esp_rom_printf("MYYK LCD DMA 40MHz PASS\n");
    for(unsigned i=0;i<sizeof(rect_wire);i+=2)myy_lcd_rgb565(rect_wire+i,0xffe0);
    if(!myy_s31_cache_sync(rect_wire,sizeof(rect_wire),CACHE_WRITEBACK_ENA))goto failed;
    uint32_t t=cycles();
    if(!dma_begin(190,300,80,40,rect_wire,sizeof(rect_wire)))goto failed;
    int state;do{state=dma_poll();}while(state==0);
    if(state<0)goto failed;
    esp_rom_printf("MYYK LCD DMA RECT BYTES=6400 CYCLES=%u\n",cycles()-t);
    esp_rom_printf("MYYK LCD DMA TX PASS; VERIFY PANEL VISUALLY (RGB bars, white grid, yellow rect)\n");
    return true;
failed:
    if(dma_active)dma_abort();
    pin_level(PIN_CS,true);pin_level(PIN_VCI,false);
    esp_rom_printf("MYYK LCD DMA FAIL SPI=%08x DMA=%08x LINK=%08x EOF=%08x\n",fail_spi,fail_dma,fail_link,fail_eof);
    return false;
}

/* Persistent interactive probe after regression. UI owns SPI/DMA after prior tests stop. */
#include "touch_model.h"
#include "ui_damage.h"
#include "ui_te.h"
#include "ui_scan.h"
#include "watchdog_probe.h"
#include "ui_clock.h"
#include "ui_glass.h"
#include "ui_wm.h"
#include "ui_wm_fast.h"
#include "ui_render_mail.h"
#include "ui_desktop.h"
#include "tone_model.h"
#include "resident.h"
#include "profile.h"
#ifndef MYY_DESKTOP_MODE
#define MYY_DESKTOP_MODE 1
#endif
_Static_assert(DESK_BYTES<=MYY_UI_BATCH_BYTES,"desktop DMA capacity");
static myy_desktop desktop;
static myy_desktop_scene desktop_scene;
#include "render.h"
extern bool myy_touch_init(void);
extern bool myy_touch_retry(void);
extern bool myy_keys_hw_init(void);
extern bool myy_keys_hw_down(void);
extern bool myy_keys_hw_irq(unsigned *);
extern unsigned myy_power_hw_status(void);
extern bool myy_power_hw_off(void);
#include "power_model.h"
extern bool myy_touch_read(myy_touch *);
/* Distinct aligned staging buffers: both rectangles are rendered and
 * cache-clean before the fresh TE edge, never modified while DMA owns them. */
static _Alignas(64) LCD_EXT uint8_t ui_patch[2][MYY_UI_BATCH_BYTES];
static bool te_enabled;
static unsigned te_edges,te_misses,te_fallbacks,te_merged,te_split,te_over_budget;
static uint32_t te_period,te_batch_max,te_retry_ms;
static unsigned scan_planned,scan_unfit,scan_late,scan_overrun;
static uint32_t scan_phase_max,scan_budget_max;
#define TE_BIT (1u<<(35u-32u))
static void te_gpio_init(void){
    REG_WRITE(GPIO_ENABLE1_W1TC_REG,TE_BIT);
    REG_CLR_BIT(IO_MUX_GPIO35_REG,MCU_SEL_M|FUN_PU|FUN_PD|SLP_SEL);
    REG_SET_BIT(IO_MUX_GPIO35_REG,(PIN_FUNC_GPIO<<MCU_SEL_S)|FUN_IE);
    FENCE();
}
static bool te_wait_edge(uint32_t *edge){
    uint32_t start=cycles();
    myy_te_edge e={0};
    /* CPU polling in this probe only. No GPIO ISR, no infinite wait. */
    do{
        if(myy_te_rising(&e,(REG_READ(GPIO_IN1_REG)&TE_BIT)!=0)){
            *edge=cycles();return true;
        }
    }while(!myy_te_timeout(start,cycles()));
    return false;
}
static bool te_qualify(void){
    uint32_t a,b;
    if(!te_wait_edge(&a)||!te_wait_edge(&b)||!myy_te_period_valid(b-a)){
        esp_rom_printf("MYYK TE GPIO35 NOT QUALIFIED; fallback\n");return false;
    }
    te_period=b-a;
    esp_rom_printf("MYYK TE GPIO35 READY period_cycles=%u nominal_us=%u\n",te_period,te_period/320u);
    return true;
}
static bool te_sync_batch(uint32_t ms,uint32_t *edge){
    if(!te_enabled && (uint32_t)(ms-te_retry_ms)>=2000u){
        te_retry_ms=ms;te_enabled=te_qualify();
    }
    if(te_enabled){
        if(te_wait_edge(edge)){te_edges++;return true;}
        te_misses++;te_enabled=false;te_retry_ms=ms;
        esp_rom_printf("MYYK TE TIMEOUT; unsynced fallback\n");
    }
    te_fallbacks++;return false;
}
static unsigned ui_flushes,ui_expanded;
static myy_wm wm;
static myy_wm_scene scene;
static myy_wm_fast_lut fast_lut;
static myy_wm_fast_scene fast_scene;
static unsigned wm_raises,wm_hides,wm_shows,wm_dual;
/* UI probe after the two-core regression; render ownership transfers to Core1.
 * Precompute a real backdrop blur once; no per-frame full-screen filtering. */
static LCD_EXT _Alignas(64) uint16_t glass_bg[MYY_LCD_W*MYY_LCD_H];
static LCD_EXT _Alignas(64) uint16_t glass_cache[MYY_LCD_W*MYY_LCD_H];
#define GLASS_LOW ((MYY_LCD_W+3u)/4u*((MYY_LCD_H+3u)/4u))
static LCD_EXT _Alignas(64) mg_rgb glass_low[GLASS_LOW],glass_scratch[GLASS_LOW];
static mg_scene glass_scene;
static uint16_t glass_tile[MG_TILE_W*MG_TILE_H];
static mg_glass_rows glass_rows;
static unsigned glass_frames;
static uint32_t glass_render_max,render_job_max;
static _Alignas(64) myy_render_mail render_mail;
static _Alignas(64) _Atomic unsigned render_start_flag,render_online;
static _Alignas(64) _Atomic unsigned panel_job;
static myy_desktop_scene power_scene;
static myy_render_stats power_stats;
static myy_render_stats render_stats(void){
    return (myy_render_stats){.frames=glass_frames,.flush=ui_flushes,.expanded=ui_expanded,.dual=wm_dual,
        .enabled=te_enabled,.edges=te_edges,.misses=te_misses,.fallback=te_fallbacks,.period=te_period,
        .merged=te_merged,.split=te_split,.over_period=te_over_budget,.batch_max=te_batch_max,
        .planned=scan_planned,.unfit=scan_unfit,.late=scan_late,.overrun=scan_overrun,
        .phase_max=scan_phase_max,.budget_max=scan_budget_max,.render_max=glass_render_max,.job_max=render_job_max};
}
static bool ui_glass_init(void){
    uint32_t t=cycles();
    for(unsigned y=0;y<MYY_LCD_H;y++){
        for(unsigned x=0;x<MYY_LCD_W;x++)glass_bg[y*MYY_LCD_W+x]=myy_glass_bg_mode(x,y,MYY_DESKTOP_MODE);
        if((y&15u)==0)myy_rwdt_feed();
    }
    uint32_t bg_cycles=cycles()-t,tb=cycles();
    if(!mg_init(&glass_scene,MYY_LCD_W,MYY_LCD_H,glass_low,sizeof(glass_low),
        glass_scratch,sizeof(glass_scratch),3)||
       !mg_background(&glass_scene,glass_bg,MYY_LCD_W*MYY_LCD_H))return false;
    while(!mg_blur_step(&glass_scene,8))myy_rwdt_feed();
    uint32_t blur_cycles=cycles()-tb,tc=cycles();
    mg_glass_rows_init(&glass_rows);
    for(unsigned y=0;y<MYY_LCD_H;y++){
        if(!mg_glass_cache_row(&glass_scene,&glass_rows,y,0xbdf7,48,glass_cache+y*MYY_LCD_W,MYY_LCD_W))return false;
        if((y&15u)==0)myy_rwdt_feed();
    }
    uint32_t fast=cycles()-tc,active=cycles()-t;
    /* Cold reference qualification of every pixel. Not part of steady-state
       cache cost; preserve the exact cache regardless of PPA candidate. */
    mg_layer l={.rect={0,0,MYY_LCD_W,MYY_LCD_H},.kind=MG_GLASS,.opacity=255,.tint_alpha=48,.color=0xbdf7};
    if(!mg_set_layer(&glass_scene,0,&l))return false;
    unsigned diff=0;tc=cycles();
    for(unsigned tile=0;tile<(unsigned)glass_scene.cols*glass_scene.rows;tile++){
        mg_rect r;
        if(!mg_render_tile(&glass_scene,tile,glass_tile,MG_TILE_W*MG_TILE_H,&r))return false;
        for(unsigned y=0;y<r.h;y++)for(unsigned x=0;x<r.w;x++)
            diff+=glass_cache[((unsigned)r.y+y)*MYY_LCD_W+(unsigned)r.x+x]!=glass_tile[y*r.w+x];
        if((tile&7u)==0)myy_rwdt_feed();
    }
    uint32_t ref=cycles()-tc;
    esp_rom_printf("MYYK GLASS CACHE %ux%u blur_rows=%u bytes=%u cycles=%u\n",
        glass_scene.bw,glass_scene.bh,glass_scene.blur_rows,
        (unsigned)(sizeof(glass_bg)+sizeof(glass_cache)+sizeof(glass_low)+sizeof(glass_scratch)),active);
    esp_rom_printf("MYYK GLASS CACHE EXACT bg=%u blur=%u fast=%u ref=%u diff=%u\n",bg_cycles,blur_cycles,fast,ref,diff);
    if(diff)return false;
    myy_rwdt_feed();
    extern int myy_s31_ppa_glass_check(const mg_rgb *,const uint16_t *);
    int ppa=myy_s31_ppa_glass_check(glass_low,glass_cache);
    esp_rom_printf("MYYK GLASS PPA QUALIFIED=%d ACTIVE=CPU-EXACT\n",ppa);
    if(ppa<0)return false;
    myy_rwdt_feed();
    return true;
}
/* Compare the optimized row compositor against the previous pixel path on
 * actual S31, before enabling it for display. No test pixels are transmitted. */
static bool ui_fast_verify(void){
    const unsigned x0=128,y0=156,w=128,h=80;
    myy_wm_scene test=scene;
    test.view[0]=(myy_wm_view){140,164,224,255};
    test.view[1]=(myy_wm_view){170,179,242,128};
    test.top=1;
    myy_wm_fast_init(&fast_lut);
    myy_wm_fast_scene f=myy_wm_fast_prepare(&test);
    uint32_t t=cycles();
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
        unsigned k=(y+y0)*MYY_LCD_W+x+x0;
        myy_lcd_rgb565(ui_patch[0]+2u*(y*w+x),myy_wm_pixel(&test,x+x0,y+y0,glass_bg[k],glass_cache[k]));
    }
    uint32_t ref=cycles()-t;t=cycles();
    for(unsigned y=0;y<h;y++){
        unsigned k=(y+y0)*MYY_LCD_W+x0;
        myy_wm_fast_row(&fast_lut,&f,glass_bg+k,glass_cache+k,x0,y+y0,w,ui_patch[1]+2u*y*w);
    }
    uint32_t fast=cycles()-t;unsigned err=0;
    for(unsigned i=0;i<2u*w*h;i++)err+=ui_patch[0][i]!=ui_patch[1][i];
    esp_rom_printf("MYYK WM FAST CHECK pixels=%u ref_cycles=%u fast_cycles=%u byte_err=%u\n",w*h,ref,fast,err);
    return err==0;
}
static void ui_render_row(unsigned x,unsigned y,unsigned w,uint8_t *out){
    unsigned k=y*MYY_LCD_W+x;
    if(MYY_DESKTOP_MODE)myy_desktop_row(desktop_scene,glass_bg+k,glass_cache+k,x,y,w,out);
    else myy_wm_fast_row(&fast_lut,&fast_scene,glass_bg+k,glass_cache+k,x,y,w,out);
}
static bool ui_wait(void){int state;do{state=dma_poll();}while(state==0);return state>0;}
static bool ui_full(bool boot){
    for(unsigned y=0;y<MYY_LCD_H;y++){
        ui_render_row(0,y,MYY_LCD_W,frames[0].wire+y*MYY_LCD_ROW_BYTES);
        if(boot&&(y&31u)==0)myy_rwdt_feed();
    }
    if(!myy_s31_cache_sync(&frames[0],sizeof(frames[0]),CACHE_WRITEBACK_ENA))return false;
    for(unsigned y=0;y<MYY_LCD_H;){
        unsigned rows=myy_lcd_strip_rows(y);
        if(!dma_begin(0,y,MYY_LCD_W,rows,frames[0].wire+y*MYY_LCD_ROW_BYTES,rows*MYY_LCD_ROW_BYTES)||!ui_wait())return false;
        y+=rows;
    }
    return true;
}
static bool ui_prepare_rect(myy_ui_damage d,unsigned slot){
    unsigned n,bytes=d.w*d.h*2u;
    if(slot>=2||bytes>sizeof(ui_patch[slot])||!myy_lcd_dma_count(bytes,&n))return false;
    for(unsigned j=0;j<d.h;j++)
        ui_render_row(d.x,d.y+j,d.w,ui_patch[slot]+2u*j*d.w);
    return myy_s31_cache_sync(ui_patch[slot],bytes,CACHE_WRITEBACK_ENA);
}
static bool ui_send_rect(myy_ui_damage d,unsigned slot){
    if(!dma_begin(d.x,d.y,d.w,d.h,ui_patch[slot],d.w*d.h*2u)||!ui_wait())return false;
    ui_flushes++;return true;
}
static bool ui_batch_send(myy_ui_batch batch,uint32_t ms){
    uint32_t render_start=cycles();
    for(unsigned i=0;i<batch.count;i++)if(!ui_prepare_rect(batch.rect[i],i))return false;
    uint32_t render_elapsed=cycles()-render_start;
    if(render_elapsed>glass_render_max)glass_render_max=render_elapsed;
    /* Wait once per scene update, not once per rectangle. CS is high and
     * all pixel buffers are ready before the fresh edge. */
    myy_scan_slot slot={0};
    bool planned=te_enabled&&myy_scan_slot_for(&batch,te_period,&slot);
    uint32_t edge=0;
    bool synced=te_sync_batch(ms,&edge);
    /* When qualification has just succeeded, plan using its measured period. */
    if(synced&&!planned)planned=myy_scan_slot_for(&batch,te_period,&slot);
    if(synced&&planned){
        scan_planned++;
        if(slot.start>scan_phase_max)scan_phase_max=slot.start;
        if(slot.budget>scan_budget_max)scan_budget_max=slot.budget;
        while((uint32_t)(cycles()-edge)<slot.start){}
        if((uint32_t)(cycles()-edge)>slot.end-slot.budget){
            /* Do not start a known-late transfer in the predicted scan band.
             * Reacquire once. All payloads remain immutable. */
            scan_late++;
            if(!te_sync_batch(ms,&edge))synced=false;
            else while((uint32_t)(cycles()-edge)<slot.start){}
        }
    }else if(synced)scan_unfit++;
    uint32_t start=cycles();
    for(unsigned i=0;i<batch.count;i++)if(!ui_send_rect(batch.rect[i],i))return false;
    uint32_t elapsed=cycles()-start;
    if(synced&&planned&&((uint32_t)(cycles()-edge)>slot.end||elapsed>slot.budget))scan_overrun++;
    if(elapsed>te_batch_max)te_batch_max=elapsed;
    if(synced&&elapsed>=te_period)te_over_budget++;
    if(batch.count==1)te_merged++;else te_split++;
    return true;
}
static bool ui_damage(myy_wm_view before,myy_wm_view after,uint32_t ms){
    myy_ui_damage old,new;
    myy_ui_batch batch;
    if(!myy_ui_damage_for(before.x,before.y,&old)||!myy_ui_damage_for(after.x,after.y,&new)||
       !myy_ui_batch_for(old,new,&batch))return false;
    if(old.x!=(unsigned)before.x||old.y!=(unsigned)before.y||old.w!=WIN_W||old.h!=WIN_H||
       new.x!=(unsigned)after.x||new.y!=(unsigned)after.y||new.w!=WIN_W||new.h!=WIN_H)ui_expanded++;
    return ui_batch_send(batch,ms);
}
/* Display hart owns all SPI commands, even during sleep/wake. Core0
 * feeds watchdog and polls PMU during the bounded transition. */
static bool panel_sleep(void){
    if(dma_active)return false;
    if(!cmd(0x28,0,0)||!cmd(0x10,0,0))return false;
    esp_rom_delay_us(120000);te_enabled=false;return true;
}
static bool panel_wake(void){
    if(dma_active||!cmd(0x11,0,0))return false;
    esp_rom_delay_us(120000);
    /* V4.2 requires complete command re-init after SLEEP OUT, no pin reset. */
    for(unsigned i=0;i<sizeof(init)/sizeof(init[0]);i++){
        if(!cmd(init[i].c,init[i].d,init[i].n))return false;
        if(init[i].delay_ms)esp_rom_delay_us(1000u*init[i].delay_ms);
    }
    desktop_scene=power_scene;
    if(!ui_full(false)||!val(0x51,0x40))return false;
    te_enabled=te_qualify();return true;
}
#include "thread_runtime.h"
/* Core1 owns render and panel operations. The mailbox is the event source;
 * this dispatcher never runs hardware callbacks on the other hart. */
static _Atomic uint32_t resident_render_runs,resident_render_max,resident_render_fail;
/* Encoded as permille+1, zero means no complete sample yet. */
static _Atomic unsigned prof_core1,prof_core0,prof_core0_active,prof_core1_peak;
/* Both values published/printed by Core0 only, same root window. */
static unsigned prof_audio_pm,prof_input_pm,prof_audio_active_pm,prof_input_active_pm;
static bool prof_split_valid,prof_split_active_valid;
static unsigned prof_touch_pm,prof_key_pm,prof_ui_other_pm,prof_delay_pm;
static unsigned prof_touch_active_pm,prof_key_active_pm,prof_ui_other_active_pm;
static bool prof_bus_valid,prof_bus_active_valid;
extern bool myy_s31_resident_stack_sample(void);
extern void myy_s31_scheduler_fault_report(void);
extern void myy_s31_resident_stack_report(void);
static bool prof_sample(nr_sched *sched,myy_profile_window *w,_Atomic unsigned *dst){
    unsigned value;
    if(myy_profile_sample(w,myy_s31_wall_cycles(),sched->root_wall_cycles,320000000u,&value)){
        if(!myy_s31_resident_stack_sample())return false;
        atomic_store_explicit(dst,value+1u,memory_order_relaxed);
        /* One writer (Core1). Peak is since render worker startup. */
        if(value+1u>atomic_load_explicit(&prof_core1_peak,memory_order_relaxed))
            atomic_store_explicit(&prof_core1_peak,value+1u,memory_order_relaxed);
    }
    return true;
}
static bool resident_render_step(void *arg){
    (void)arg;
        if(MYY_DESKTOP_MODE){
            unsigned request=atomic_load_explicit(&panel_job,memory_order_acquire);
            if(request==PANEL_SLEEP||request==PANEL_WAKE){
                bool ok=request==PANEL_SLEEP?panel_sleep():panel_wake();
                power_stats=render_stats();
                atomic_store_explicit(&panel_job,ok?PANEL_DONE:PANEL_FAIL,memory_order_release);
                if(!ok)return false;
                return true;
            }
            myy_desktop_scene next;uint32_t ms;
            if(!myy_desktop_take(&render_mail,&next,&ms)){return true;}
            uint32_t start=cycles();myy_ui_batch batches[4];unsigned count=myy_desktop_batches(desktop_scene,next,batches);bool ok=true;
            desktop_scene=next;
            for(unsigned i=0;i<count&&ok;i++)ok=ui_batch_send(batches[i],ms);
            if(count&&ok)glass_frames++;
            uint32_t elapsed=cycles()-start;if(elapsed>render_job_max)render_job_max=elapsed;
            myy_render_finish(&render_mail,render_stats(),ok);
            if(!ok)return false;
            return true;
        }
        myy_wm_scene next;uint32_t ms;
        if(!myy_render_take(&render_mail,&next,&ms)){return true;}
        uint32_t start=cycles();myy_wm_scene before=scene;
        unsigned dirty=myy_wm_dirty(before,next);bool ok=true;
        scene=next;fast_scene=myy_wm_fast_prepare(&scene);
        if(dirty==3u)wm_dual++;
        for(unsigned i=0;i<MYY_WM_COUNT;i++)if(dirty&(1u<<i)){
            if(!ui_damage(before.view[i],scene.view[i],ms)){ok=false;break;}
        }
        if(ok&&dirty)glass_frames++;
        uint32_t elapsed=cycles()-start;if(elapsed>render_job_max)render_job_max=elapsed;
        myy_render_finish(&render_mail,render_stats(),ok);
        return ok; /* Core0 stops feeding watchdog. Never reuse failed buffers. */

}
#if MYY_WAV_PLAYER && MYY_NORMAL_PLAYER
extern void myy_wav_hash_worker(void);
extern bool myy_wav_hash_pending(void);
extern void myy_s31_pcm_verify_worker(void);
extern bool myy_s31_pcm_verify_pending(void);
#endif
void myy_s31_ui_render_worker(void){
    while(!atomic_load_explicit(&render_start_flag,memory_order_acquire))esp_rom_delay_us(100);
    static nr_sched sched;nr_init(&sched,cycles);
    int id=nr_add(&sched,1,resident_render_step,0);
    if(id<0)return;
#if MYY_PERSIST_FLASH
    myy_player_flash_render_online();
#endif
    atomic_store_explicit(&render_online,1,memory_order_release);
    myy_profile_window profile={0};myy_profile_init(&profile,myy_s31_wall_cycles(),sched.root_wall_cycles);
    for(;;){
#if MYY_PERSIST_FLASH
        if(!dma_active)myy_player_flash_render_checkpoint();
#endif
        unsigned request=atomic_load_explicit(&panel_job,memory_order_acquire);
        unsigned state=atomic_load_explicit(&render_mail.state,memory_order_acquire);
        if((MYY_DESKTOP_MODE&&(request==PANEL_SLEEP||request==PANEL_WAKE))||state==MYY_RENDER_READY){
            if(!nr_post(&sched,(unsigned)id))return;
            int r=nr_run(&sched);
            atomic_store_explicit(&resident_render_runs,sched.task[id].runs,memory_order_relaxed);
            atomic_store_explicit(&resident_render_max,sched.task[id].max_wall,memory_order_relaxed);
            if(r<0){atomic_store_explicit(&resident_render_fail,1,memory_order_release);return;}
        }
#if MYY_WAV_PLAYER && MYY_NORMAL_PLAYER
        myy_wav_hash_worker();
        myy_s31_pcm_verify_worker();
        if(myy_wav_hash_pending()||myy_s31_pcm_verify_pending())continue;
#endif
        uint32_t audio_cap=myy_thread_audio_poll();
        uint32_t cap=myy_thread_poll(1,false);
        if(audio_cap&&(!cap||audio_cap<cap))cap=audio_cap;
        request=atomic_load_explicit(&panel_job,memory_order_acquire);
        state=atomic_load_explicit(&render_mail.state,memory_order_acquire);
        if(!((MYY_DESKTOP_MODE&&(request==PANEL_SLEEP||request==PANEL_WAKE))||state==MYY_RENDER_READY))
            myy_s31_idle_wait_limit(100,true,true,cap);
        myy_s31_idle_sample(myy_s31_wall_cycles());
        if(!prof_sample(&sched,&profile,&prof_core1)){atomic_store_explicit(&resident_render_fail,1,memory_order_release);return;}
    }
}
extern bool myy_s31_dac_prepare(void);
extern void myy_s31_dac_hold_reset(void);
extern bool myy_s31_tone_run(unsigned,unsigned);
extern void myy_s31_stream_poll(void);
extern void myy_s31_stream_cancel(void);
extern unsigned myy_s31_stream_state(void);
#if MYY_WAV_PLAYER
extern bool myy_s31_wav_active(void),myy_s31_source_seeking(void);
extern bool myy_s31_source_analog_active(void);
extern unsigned myy_s31_source_level_now(void);
extern void myy_s31_source_pause(void),myy_s31_source_set_level(unsigned),myy_s31_source_control_poll(void);
static bool source_replay;
#if MYY_NORMAL_PLAYER
#include "music_library_cache.h"
#include "play_order.h"
#include "sd_resident.h"
#include "wav_source.h"
#ifndef LCD_EXT
#define LCD_EXT
#endif
static LCD_EXT music_library catalog;
static LCD_EXT myy_play_order media_order;
static unsigned media_mode,media_level=MYY_TONE_DEFAULT_LEVEL,media_filter,media_gain,media_eq,media_balance;
extern bool myy_s31_dac_set_filter(unsigned);
extern void myy_s31_dac_set_gain(unsigned);
extern void myy_s31_dsp_set_eq(unsigned);
extern void myy_s31_dsp_set_balance(unsigned);
static unsigned track_index,media_request,media_skip_req,media_skip_left;
static bool media_skip_auto;
static unsigned media_tail_skips;
static bool catalog_started,catalog_reported,track_started;
static bool sd_test_scanned=true,sd_test_active;
static unsigned sd_test_entries;
static LCD_EXT fs_dir sd_test_dir;
static LCD_EXT fs_entry sd_test_entry;
extern bool myy_s31_source_start_sd_test(const fs_entry *);
static bool sd_test_name(const char *name){
    const char *want="MYYTEST.FLAC";
    for(;*want;want++,name++){char c=*name;if(c>='a'&&c<='z')c-=32;if(c!=*want)return false;}
    return !*name;
}
enum {MEDIA_NONE,MEDIA_PLAY,MEDIA_PREV,MEDIA_NEXT,MEDIA_STOP,MEDIA_PICK,MEDIA_SEEK};
extern bool myy_s31_storage_normal(void),myy_s31_source_normal_ready(void);
extern bool myy_s31_source_start_entry_level(const fs_entry *,unsigned);
extern unsigned myy_s31_source_result(void),myy_s31_source_progress(void);
extern bool myy_s31_source_paused(void),myy_s31_source_seeking(void),myy_s31_source_seek(const fs_entry *,unsigned);
extern unsigned myy_s31_source_seconds(void),myy_s31_source_duration(void);
#if MYY_WAV_CONTINUOUS
extern void myy_s31_source_cross_offer(const fs_entry *,unsigned);
extern bool myy_s31_source_cross_take(unsigned *);
#endif
#if MYY_PERSIST_FLASH
#include "player_persistence.h"
static LCD_EXT mp_verify persist_verify;
static const pj_io *persist_io;
static uint32_t persist_a,persist_b,persist_dirty_at;
static bool persist_memory_valid,persist_written_valid,persist_verify_pending,persist_catalog_pending,persist_dirty;
static unsigned persist_pos,persist_seconds,persist_duration;
static mp_state persist_memory,persist_written;
extern bool myy_s31_source_start_entry_at_level(const fs_entry *,unsigned,unsigned);
static bool persist_equal(mp_state a,mp_state b){return mp_eq(a.selected,b.selected)&&mp_eq(a.browse,b.browse)&&a.volume==b.volume&&a.mode==b.mode&&a.pos==b.pos&&a.seconds==b.seconds&&a.duration==b.duration&&a.filter==b.filter&&a.gain==b.gain&&a.eq==b.eq&&a.balance==b.balance;}
static void persist_sample(void){
    if(!sd_test_active&&myy_s31_wav_active()&&!myy_s31_source_seeking()){
        unsigned p=myy_s31_source_progress();persist_pos=p<1000u?p:999u;
        persist_duration=myy_s31_source_duration();persist_seconds=myy_s31_source_seconds();
        if(persist_seconds>persist_duration)persist_seconds=persist_duration;
    }
}
static mp_state persist_snapshot(void){
    return (mp_state){mp_track_id(&catalog,track_index),mp_track_id(&catalog,desktop.list_base),media_level,media_mode,persist_pos,persist_seconds,persist_duration,media_filter,media_gain,media_eq,media_balance};
}
static void persist_begin(st_service *st){
    persist_io=myy_player_flash_io();
    if(!persist_io||!myy_sd_resident_identity(&persist_a,&persist_b)){persist_io=0;ml_start(&catalog,&st->volume);return;}
    persist_memory_valid=mp_state_restore(persist_io,persist_a,persist_b,&persist_memory);
    if(persist_memory_valid){persist_written=persist_memory;persist_written_valid=true;}
    if(mp_catalog_restore(&catalog,persist_io,persist_a,persist_b,myy_source_format)){
        mp_verify_start(&persist_verify,&st->volume);persist_verify_pending=true;
        esp_rom_printf("MYYK PERSIST LIBRARY LOAD=PASS TRACKS=%u BACKGROUND_VERIFY=1\n",catalog.count);
    }else{ml_start(&catalog,&st->volume);persist_catalog_pending=true;esp_rom_printf("MYYK PERSIST LIBRARY LOAD=MISS AUTO_SCAN=1\n");}
}
static void persist_restore(void){
    if(!persist_memory_valid)return;
    unsigned ix=mp_find(&catalog,persist_memory.selected),base=mp_find(&catalog,persist_memory.browse);
    track_index=ix==MP_NONE?0u:ix;desktop.list_base=base==MP_NONE?0u:(base/DESK_LIST_ROWS)*DESK_LIST_ROWS;
    media_level=persist_memory.volume;desktop.volume=media_level;media_mode=persist_memory.mode;desktop.play_mode=media_mode;
    media_filter=persist_memory.filter;desktop.dac_filter=media_filter;(void)myy_s31_dac_set_filter(media_filter);
    media_gain=persist_memory.gain;desktop.hp_gain=media_gain;myy_s31_dac_set_gain(media_gain);
    media_eq=persist_memory.eq;desktop.eq_preset=media_eq;myy_s31_dsp_set_eq(media_eq);
    media_balance=persist_memory.balance;desktop.balance=media_balance;myy_s31_dsp_set_balance(media_balance);
    persist_pos=ix==MP_NONE?0u:persist_memory.pos;
    persist_seconds=ix==MP_NONE?0u:persist_memory.seconds;persist_duration=ix==MP_NONE?0u:persist_memory.duration;
    persist_memory_valid=false;
    esp_rom_printf("MYYK PERSIST STATE RESTORE TRACK=%u POS=%u VOL=%u MODE=%u AUTO_PLAY=0\n",track_index+1u,persist_pos,media_level,media_mode);
}
static void persist_rebuild(st_service *st){
    persist_memory=persist_snapshot();persist_memory_valid=true;persist_verify_pending=false;persist_catalog_pending=true;
    ml_start(&catalog,&st->volume);catalog_reported=false;
}
static void persist_commit(bool force){
    if(!persist_io||!myy_player_flash_io()||!catalog.done||catalog.error||catalog.limited||myy_s31_stream_state()==1u||myy_s31_wav_active()||myy_s31_source_seeking())return;
    if(persist_catalog_pending){
        bool ok=mp_catalog_save(&catalog,persist_io,persist_a,persist_b);persist_catalog_pending=false;
        esp_rom_printf("MYYK PERSIST LIBRARY SAVE=%s TRACKS=%u BYTES=%u TF_WRITE=0\n",ok?"PASS":"FAIL",catalog.count,12u+catalog.count*12u+((catalog.name_used+3u)&~3u));
        if(!ok)return;
    }
    mp_state state=persist_snapshot();
    if(persist_written_valid&&persist_equal(state,persist_written)){persist_dirty=false;return;}
    uint32_t now=myy_s31_wall_cycles();
    if(!persist_dirty||!persist_equal(state,persist_memory)){persist_memory=state;persist_dirty_at=now;persist_dirty=true;}
    if(!force&&(uint32_t)(now-persist_dirty_at)<640000000u)return;
    bool ok=mp_state_save(persist_io,persist_a,persist_b,&state);
    if(ok){persist_written=state;persist_written_valid=true;}persist_dirty=false;
    esp_rom_printf("MYYK PERSIST STATE SAVE=%s TRACK=%u POS=%u VOL=%u MODE=%u\n",ok?"PASS":"FAIL",track_index+1u,state.pos,state.volume,state.mode);
}
static void persist_idle_tick(void){
    if(!persist_io||!myy_player_flash_io()||!catalog.done||catalog.error||myy_s31_wav_active()||myy_s31_source_seeking()||media_request||media_skip_req)return;
    st_service *st=myy_sd_resident_service();if(!st)return;
    if(persist_verify_pending){
        mp_verify_step(&persist_verify,&catalog,myy_source_format);
        if(persist_verify.done){
            persist_verify_pending=false;
            esp_rom_printf("MYYK PERSIST VERIFY DONE VISITED=%u CHANGED=%u ERROR=%u\n",persist_verify.visited,(unsigned)persist_verify.changed,(unsigned)persist_verify.error);
            if(persist_verify.changed&&!persist_verify.error){persist_rebuild(st);return;}
        }
    }
    persist_commit(false);
}
#endif
/* Root-only; UI requests are consumed after audio and UI safe points. */
static void media_poll(void){
    st_service *st=myy_sd_resident_service();
    if(!st){
        sd_test_scanned=true;
        if(sd_test_active){sd_test_active=false;esp_rom_printf("MYYK SD MUSIC TEST RESULT=FAIL REASON=STORAGE_OFFLINE\n");}
        if(myy_s31_source_seeking())myy_s31_stream_cancel();
        media_request=media_skip_req=MEDIA_NONE;media_skip_left=0;track_started=false;
        if(catalog_started&&!catalog_reported){catalog.done=true;catalog.error=FS_IO;catalog_reported=true;esp_rom_printf("MYYK LIBRARY RESULT=FAIL REASON=STORAGE_OFFLINE WRITE=0\n");}
        return;
    }
    if(!catalog_started){catalog_started=true;
#if MYY_PERSIST_FLASH
        persist_begin(st);
#else
        mlc_start(&catalog,&st->volume);
#endif
    }
    if(!catalog.done){mlc_step(&catalog,&st->volume,myy_source_format);myy_rwdt_feed();return;}
    if(!catalog_reported){catalog_reported=true;
#if MYY_PERSIST_FLASH
        if(!catalog.error)persist_restore();
#endif
        esp_rom_printf("MYYK LIBRARY CACHE STATUS=%u ROOT_VISITS=%u MODE=%s WRITE=0\n",catalog.cache_status,catalog.cache_root_visits,catalog.cached?(MYY_PERSIST_FLASH?"FLASH":"MANIFEST"):"SCAN");
        esp_rom_printf("MYYK LIBRARY RESULT=%s TRACKS=%u VISITED=%u LIMITED=%u SKIPPED=%u WRITE=0\n",catalog.error?"FAIL":"PASS",catalog.count,catalog.visited,(unsigned)catalog.limited,catalog.skipped);
        esp_rom_printf("MYYK LIBRARY INDEX TRACK_CAP=%u NAME_USED=%u NAME_CAP=%u INDEX_BYTES=%u LIMIT_REASON=%u DEPTH_CAP=%u VISIT_CAP=%u\n",ML_CAPACITY,catalog.name_used,ML_NAME_BYTES,(unsigned)sizeof(catalog),catalog.limit_reason,ML_DEPTH,ML_BUDGET);
        if(media_mode==MYY_ORDER_SHUFFLE&&catalog.count)po_shuffle(&media_order,catalog.count,track_index,desktop.start);
    }
    /* An explicitly named root file opts in to one full muted test per boot.
     * Do not change the selected song, its position or auto-advance state. */
    if(sd_test_active){
        if(media_request){myy_s31_stream_cancel();sd_test_active=false;esp_rom_printf("MYYK SD MUSIC TEST RESULT=CANCEL REASON=USER_REQUEST\n");}
        else if(myy_s31_wav_active()||myy_s31_source_seeking())return;
        else {sd_test_active=false;esp_rom_printf("MYYK SD MUSIC TEST END SOURCE_RESULT=%u CHECK=SD_MUSIC_VERIFY\n",myy_s31_source_result());}
    }
    if(!sd_test_scanned){
        if(media_request||catalog.error){sd_test_scanned=true;}
        else {
            fs_result e=sd_test_entries?FS_OK:fs_root(&st->volume,&sd_test_dir);
            for(unsigned i=0;i<8u&&e==FS_OK&&sd_test_entries<256u;i++){
                e=fs_next(&sd_test_dir,&sd_test_entry);if(e)break;sd_test_entries++;
                if(!sd_test_entry.dir&&sd_test_name(sd_test_entry.name)){
                    sd_test_scanned=true;
                    esp_rom_printf("MYYK SD MUSIC TEST START NAME=%s OUTPUT=MUTED_ONLY\n",sd_test_entry.name);
                    sd_test_active=myy_s31_source_start_sd_test(&sd_test_entry);
                    if(!sd_test_active)esp_rom_printf("MYYK SD MUSIC TEST RESULT=REJECT SOURCE_RESULT=%u\n",myy_s31_source_result());
                    return;
                }
            }
            if(e||sd_test_entries>=256u){sd_test_scanned=true;esp_rom_printf("MYYK SD MUSIC TEST SKIP ROOT_ENTRIES=%u FS=%u\n",sd_test_entries,e);}
            if(!sd_test_scanned)return;
        }
    }
    unsigned req=media_request;media_request=MEDIA_NONE;
#if MYY_WAV_CONTINUOUS
    unsigned crossed_index;
    if(myy_s31_source_cross_take(&crossed_index)&&crossed_index<catalog.count){
        track_index=crossed_index;if(media_mode==MYY_ORDER_SHUFFLE)po_align(&media_order,track_index);
        media_skip_req=MEDIA_NONE;media_skip_left=0;
#if MYY_PERSIST_FLASH
        persist_pos=persist_seconds=persist_duration=0;
#endif
    }
    if(req||desktop.play_mode!=media_mode)myy_s31_source_cross_offer(0,0);
#endif
#if MYY_PERSIST_FLASH
    persist_sample();
#endif
    if(catalog.error||!catalog.count){media_skip_req=MEDIA_NONE;media_skip_left=0;return;}
    if(desktop.play_mode!=media_mode){
        media_mode=desktop.play_mode<MYY_ORDER_COUNT?desktop.play_mode:MYY_ORDER_SEQUENCE;
        media_skip_req=MEDIA_NONE;media_skip_left=0;media_skip_auto=false;
        if(media_mode==MYY_ORDER_SHUFFLE)po_shuffle(&media_order,catalog.count,track_index,desktop.start);
        esp_rom_printf("MYYK LIBRARY MODE=%u\n",media_mode);
    }
    if(req){media_skip_req=MEDIA_NONE;media_skip_left=0;media_skip_auto=false;media_tail_skips=0;}
    if(track_started&&!myy_s31_wav_active()&&!myy_s31_source_seeking()){
        track_started=false;
        unsigned result=myy_s31_source_result();
#if MYY_PERSIST_FLASH
        if(result==2u||result==5u)persist_pos=persist_seconds=persist_duration=0;
#endif
        esp_rom_printf("MYYK LIBRARY END INDEX=%u RESULT=%u\n",track_index+1u,result);
        if(result==2u)media_tail_skips=0;
        bool tail_skip=result==5u&&media_tail_skips<32u&&media_tail_skips+1u<catalog.count;
        if(!req&&(result==2u||tail_skip)){
            if(media_mode==MYY_ORDER_ONE&&result==2u)req=MEDIA_PLAY;
            else if(media_mode!=MYY_ORDER_ONE&&(media_mode!=MYY_ORDER_SEQUENCE||track_index+1u<catalog.count)){
                if(tail_skip)media_tail_skips++;
                esp_rom_printf("MYYK LIBRARY AUTO NEXT FROM=%u MODE=%u REASON=%s TAIL_SKIPS=%u\n",track_index+1u,media_mode,tail_skip?"FILE_TAIL_REJECT":"EOF",media_tail_skips);
                req=MEDIA_NEXT;media_skip_auto=media_mode==MYY_ORDER_SEQUENCE;
                media_skip_left=media_skip_auto?catalog.count-track_index-1u:catalog.count;
                if(media_skip_left>32u)media_skip_left=32u;
            }
        }
    }
    if(!req&&media_skip_req){req=media_skip_req;media_skip_req=MEDIA_NONE;}
    if(req==MEDIA_PICK&&desktop.list_pick>=catalog.count)return;
    if(req==MEDIA_SEEK){
        if((myy_s31_wav_active()||myy_s31_source_seeking())&&desktop.seek_index==track_index&&ml_entry(&catalog,track_index,&catalog.scratch))track_started=myy_s31_source_seek(&catalog.scratch,desktop.seek_pos);
        return;
    }
    if(req==MEDIA_PLAY&&myy_s31_source_seeking()){if(myy_s31_source_paused())myy_s31_source_pause();return;}
    if(req==MEDIA_PLAY&&myy_s31_wav_active()){myy_s31_source_pause();return;}
    if(!req)return;
    if(myy_s31_wav_active()||myy_s31_source_seeking()){
        myy_s31_stream_cancel();track_started=false;
        if(myy_s31_source_result()!=4u){esp_rom_printf("MYYK LIBRARY SWITCH RESULT=FAIL REASON=STOP RESULT_CODE=%u\n",myy_s31_source_result());return;}
    }
    if(req==MEDIA_STOP){
#if MYY_PERSIST_FLASH
        persist_commit(true);
#endif
        return;
    }
#if MYY_PERSIST_FLASH
    if(req==MEDIA_NEXT||req==MEDIA_PREV||req==MEDIA_PICK)persist_pos=persist_seconds=persist_duration=0;
#endif
    if(req==MEDIA_NEXT||req==MEDIA_PREV){
        if(!media_skip_left){media_skip_left=catalog.count>32u?32u:catalog.count;media_skip_auto=false;}
        track_index=po_move(&media_order,track_index,catalog.count,media_mode,req==MEDIA_NEXT?1:-1);
        media_skip_left--;
    }
    if(req==MEDIA_PICK){track_index=desktop.list_pick;if(media_mode==MYY_ORDER_SHUFFLE)po_align(&media_order,track_index);}
    if(!mlc_entry(&catalog,&st->volume,track_index,&catalog.scratch,myy_rwdt_feed)){
        if(catalog.cached){
            esp_rom_printf("MYYK LIBRARY CACHE STALE INDEX=%u FALLBACK=SCAN WRITE=0\n",track_index+1u);
#if MYY_PERSIST_FLASH
            persist_rebuild(st);track_index=desktop.list_base=0;
#else
            mlc_fallback(&catalog,&st->volume,ML_CACHE_STALE);catalog_reported=false;track_index=desktop.list_base=0;
#endif
            media_skip_req=MEDIA_NONE;media_skip_left=0;media_skip_auto=false;
        }return;
    }
    esp_rom_printf("MYYK LIBRARY SELECT INDEX=%u TOTAL=%u NAME=%s\n",track_index+1u,catalog.count,catalog.scratch.name);
#if MYY_PERSIST_FLASH
    if(req==MEDIA_PLAY&&persist_pos)track_started=myy_s31_source_start_entry_at_level(&catalog.scratch,persist_pos,media_level);
    else track_started=myy_s31_source_start_entry_level(&catalog.scratch,media_level);
#else
    track_started=myy_s31_source_start_entry_level(&catalog.scratch,media_level);
#endif
    if(track_started){
        media_skip_req=MEDIA_NONE;media_skip_left=0;
        desktop.volume=media_level;
    }else{
        unsigned result=myy_s31_source_result();
        bool advance=result==5u&&(req==MEDIA_NEXT||req==MEDIA_PREV)&&media_skip_left&&(!media_skip_auto||track_index+1u<catalog.count);
        esp_rom_printf("MYYK LIBRARY START RESULT=%s INDEX=%u CODE=%u CONTINUE=%u REMAIN=%u\n",result==5u?"SKIP":"FAIL",track_index+1u,result,(unsigned)advance,media_skip_left);
        if(advance)media_skip_req=req;else {media_skip_req=MEDIA_NONE;media_skip_left=0;}
    }
}
/* Prefetch only while idle. No active stream, no decoder context change,
 * no synchronous extra SD reads against a live PCM deadline. One fill/poll. */
static void media_prime_idle(void){
    if(!catalog.done||catalog.error||!catalog.count||track_started||media_request||media_skip_req||
       myy_s31_stream_state()==1u||myy_s31_wav_active()||myy_s31_source_seeking())return;
    st_service *st=myy_sd_resident_service();if(!st||!st->prime_cache)return;
    unsigned next=0;bool has_next=po_next_auto(&media_order,track_index,catalog.count,media_mode,&next);
    for(unsigned slot=0;slot<ST_PRIME_LINES;slot++){
        if(slot&&(!has_next||next==track_index))break;
        unsigned index=slot?next:track_index;
        if(index>=catalog.count||!catalog.tracks[index].first||!ml_entry(&catalog,index,&catalog.scratch))continue;
        uint32_t begin=myy_s31_wall_cycles();unsigned r=st_prime_entry(st,slot,&catalog.scratch);
        if(r==ST_PRIME_SAME||r==ST_PRIME_SKIP)continue;
        esp_rom_printf("MYYK SOURCE IDLE PRIME SLOT=%u TRACK=%u RESULT=%s US=%u\n",slot,index+1u,r==ST_PRIME_READ?"READ":r==ST_PRIME_CACHED?"CACHE":"FAIL",(unsigned)((myy_s31_wall_cycles()-begin)/320u));
        break;
    }
}
/* No lookup I/O here: next-track locators must already be verified by the catalog. */
extern bool myy_s31_source_ahead_ready(void);
extern void myy_s31_source_ahead(const fs_entry *),myy_s31_source_ahead_fault(void);
static void media_prime_active(void){
    if(!catalog.done||catalog.error||!track_started||media_request||media_skip_req||!myy_s31_source_ahead_ready())return;
    unsigned next=0;const fs_entry *e=0;
    if(po_next_auto(&media_order,track_index,catalog.count,media_mode,&next)&&next!=track_index&&next<catalog.count&&catalog.tracks[next].first&&ml_entry(&catalog,next,&catalog.scratch))e=&catalog.scratch;
#if MYY_WAV_CONTINUOUS
    /* Same non-mutating successor prediction as the EOF path. Commit the
     * shuffle cursor only on cross_take in media_poll. */
    unsigned planned=0;
    if(e&&po_cross_next(&media_order,track_index,catalog.count,media_mode,&planned)&&planned==next)myy_s31_source_cross_offer(e,next);
    else myy_s31_source_cross_offer(0,0);
#endif
    myy_s31_source_ahead(e);
}
extern uint32_t myy_s31_stream_384_progress(void);
/* Copy only visible rows; no catalog pointer crosses the render mailbox. */
static void media_view_refresh(void){
    static unsigned last_count=~0u,last_index=~0u,last_base=~0u;
    desktop.list_count=catalog.done&&!catalog.error&&myy_sd_resident_service()?catalog.count:0u;
    desktop.list_selected=track_index;
    if(!desktop.list_count)desktop.list_base=0;
    else if(desktop.list_base>=desktop.list_count)desktop.list_base=((desktop.list_count-1u)/DESK_LIST_ROWS)*DESK_LIST_ROWS;
    static bool last_test;
    bool muted_test=sd_test_active||(myy_s31_stream_384_progress()!=0&&!myy_s31_source_analog_active());
    if(muted_test){if(!last_test)ml_preview("384K TEST MUTED",desktop.media_name,DESK_TITLE_CHARS);}
    else if(last_test||last_count!=desktop.list_count||last_index!=track_index)
        ml_preview(desktop.list_count?ml_name(&catalog,track_index):"",desktop.media_name,DESK_TITLE_CHARS);
    if(last_count!=desktop.list_count||last_base!=desktop.list_base)
        for(unsigned j=0;j<DESK_LIST_ROWS;j++)ml_preview(desktop.list_base+j<desktop.list_count?ml_name(&catalog,desktop.list_base+j):"",desktop.list_names[j],DESK_NAME_CHARS);
    last_test=muted_test;last_count=desktop.list_count;last_index=track_index;last_base=desktop.list_base;
}
#endif
#endif
extern uint32_t myy_s31_stream_384_progress(void);
extern bool myy_s31_dac_is_ready(void);
static bool resident_audio_step(void *arg){(void)arg;myy_s31_stream_poll();return true;}
#if defined(MYY_SD_RESIDENT) && MYY_SD_RESIDENT && defined(MYY_NATIVE_PREEMPT_PROBE) && MYY_NATIVE_PREEMPT_PROBE
extern bool myy_native_preempt_storage_ready(void);
extern bool myy_s31_storage_poll(void);
#ifndef MYY_SD_AUDIO_OVERLAP
#define MYY_SD_AUDIO_OVERLAP 0
#endif
#if MYY_SD_AUDIO_OVERLAP
/* The SD wait hook nests only the existing highest-priority audio service.
 * The dispatcher accounts for child wall time without double-counting. */
#include "storage_overlap.h"
extern bool myy_s31_storage_prepare(void),myy_s31_storage_verified(void);
extern bool myy_s31_storage_overlap_step(bool (*)(void));
extern void myy_s31_storage_abort(void),myy_s31_storage_report(void);
extern unsigned myy_s31_storage_dma_wait_audio(void);
static st_overlap storage_overlap;
static nr_sched *storage_sched;
static unsigned storage_audio_id;
static bool storage_overlap_mode,storage_overlap_reported,storage_overlap_ok;
static bool storage_audio_checkpoint(void){
    uint32_t at=cycles();
    if(!so_due(&storage_overlap,at))return false;
    bool ok=myy_s31_stream_384_progress()!=0&&nr_post(storage_sched,storage_audio_id)&&nr_run(storage_sched)==1;
    /* Gap measured at dispatch entry; next checkpoint includes audio work. */
    so_checkpoint(&storage_overlap,myy_s31_stream_384_progress(),at,ok);
    myy_thread_audio_window(myy_s31_stream_384_progress());
    return ok;
}
static void storage_overlap_finish(bool ok){
    storage_overlap_reported=true;storage_overlap_ok=ok;
    if(!ok)myy_s31_storage_abort();
}
static void storage_overlap_log(void){
    bool ok=storage_overlap_ok;
    esp_rom_printf("MYYK STORAGE AUDIO OVERLAP RESULT=%s RATE=384000 DMA_FIRST=%u DMA_LAST=%u DMA_DELTA=%u STEPS=%u CHECKPOINTS=%u DMA_WAIT_AUDIO=%u MAX_STEP_GAP_US=%u WINDOW_OK=%u WRITE=0 MODE=COOPERATIVE_WAIT PCM_SUITE=SEPARATE\n",ok?"PASS":"FAIL",(unsigned)storage_overlap.first,(unsigned)storage_overlap.last,(unsigned)(storage_overlap.last-storage_overlap.first),storage_overlap.steps,storage_overlap.checkpoints,myy_s31_storage_dma_wait_audio(),(unsigned)(storage_overlap.max_gap/320u),(unsigned)!storage_overlap.bad);
}
#endif
static bool resident_storage_step(void *arg){
#if MYY_SD_AUDIO_OVERLAP
    if(storage_overlap_mode){
        if(!so_begin(&storage_overlap,myy_s31_stream_384_progress(),cycles())){storage_overlap.bad=true;storage_overlap_finish(false);*(bool *)arg=false;return true;}
        bool more=myy_s31_storage_overlap_step(storage_audio_checkpoint);
        if(!so_end(&storage_overlap,myy_s31_stream_384_progress(),cycles())){storage_overlap_finish(false);more=false;}
        else if(!more)storage_overlap_finish(so_pass(&storage_overlap)&&myy_s31_storage_verified()&&myy_s31_storage_dma_wait_audio()!=0);
        *(bool *)arg=more;return true;
    }
#endif
    *(bool *)arg=myy_s31_storage_poll();return true;
}
#endif
typedef struct {
    nr_sched sched; unsigned audio_id, ui_id; uint32_t delay_us;
    bool touch_online,key_pmu,dac_prepared,i2s_qualified;
    myy_render_stats stats;myy_wm_scene submitted;myy_desktop_scene desk_submitted;
    unsigned opens,backs,accents,samples,errors,events,moves,bad,issued,completed,coalesced,busy_samples;
    myy_touch last;myy_ui_clock clock;
    uint32_t fed,reported,issued_ms,key_poll,touch_retry_at,key_retry_at;
    uint32_t touch_poll,pmu_poll,touch_reads,pmu_reads,touch_skips,pmu_skips,touch_gap_max;
    bool touch_held;
    myy_keys keys;unsigned key_events,key_errors;myy_power power;
    uint32_t panel_at;bool wait_release;
    uint32_t stress_last,manual_last;unsigned stress_events,stream_reported,analog_channel;
    bool analog_armed;uint32_t analog_at;
    uint64_t touch_wall,key_wall,delay_wall;
    uint32_t touch_max,key_max,skipped_audio;
    unsigned report_phase;
    uint32_t report_max,root_media_max,root_seek_max,root_persist_max,root_prime_max,root_audio_max,root_ui_max,root_async_max;
} resident_ui;
extern unsigned myy_touch_report_bytes(void);
extern bool myy_touch_irq_hint(void);
static bool profiled_touch_read(resident_ui *u,myy_touch *t){
    uint32_t now=myy_ui_clock_update(&u->clock,myy_s31_wall_cycles());
    uint32_t gap=now-u->touch_poll;
    if(u->touch_reads&&gap>u->touch_gap_max)u->touch_gap_max=gap;
    u->touch_poll=now;u->touch_reads++;
    uint32_t start=cycles();bool ok=myy_touch_read(t);uint32_t d=cycles()-start;
    u->touch_wall+=d;if(d>u->touch_max)u->touch_max=d;return ok;
}
static bool profiled_key_irq(resident_ui *u,unsigned *irq){
    uint32_t start=cycles();bool ok=myy_keys_hw_irq(irq);uint32_t d=cycles()-start;
    u->key_wall+=d;if(d>u->key_max)u->key_max=d;return ok;
}
static bool resident_audio_checkpoint(resident_ui *u){
    if(myy_s31_stream_state()!=1u){u->skipped_audio++;return true;}
    return nr_post(&u->sched,u->audio_id)&&nr_run(&u->sched)==1;
}
#ifndef MYY_AUDIO_AUTO_UI
#define MYY_AUDIO_AUTO_UI 1
#endif
static bool resident_ui_step(void *arg){
    resident_ui *u=arg;
        myy_touch t;uint32_t ms=myy_ui_clock_update(&u->clock,myy_s31_wall_cycles());
        unsigned state=atomic_load_explicit(&render_mail.state,memory_order_acquire);
        if(state==MYY_RENDER_FAIL){myy_s31_stream_cancel();esp_rom_printf("MYYK UI CORE1 RENDER FAIL\n");myy_s31_scheduler_fault_report();return false;}
        if(myy_render_collect(&render_mail,&u->stats)){u->completed++;state=MYY_RENDER_EMPTY;}
        unsigned pj=atomic_load_explicit(&panel_job,memory_order_acquire);
        if(pj==PANEL_FAIL){myy_s31_stream_cancel();esp_rom_printf("MYYK POWER PANEL FAIL\n");return false;}
        if(u->power.inflight&&pj!=PANEL_DONE&&(uint32_t)(ms-u->panel_at)>1500u){myy_s31_stream_cancel();esp_rom_printf("MYYK POWER PANEL TIMEOUT\n");return false;}
        if(u->power.inflight&&pj==PANEL_DONE){
            myy_power_complete(&u->power);u->stats=power_stats;
            atomic_store_explicit(&panel_job,PANEL_IDLE,memory_order_release);
            if(!u->power.asleep){u->desk_submitted=power_scene;u->wait_release=true;}
            esp_rom_printf("MYYK POWER SCREEN=%s\n",u->power.asleep?"SLEEP":"ON");
        }
        if(state!=MYY_RENDER_EMPTY&&(uint32_t)(ms-u->issued_ms)>1000u){
            myy_s31_stream_cancel();esp_rom_printf("MYYK UI CORE1 RENDER TIMEOUT state=%u\n",state);myy_s31_scheduler_fault_report();return false;
        }
        myy_wm_scene before=myy_wm_snapshot(&wm);
        myy_desktop_scene desk_before=myy_desktop_snapshot(&desktop,ms);
        if(myy_power_blocked(&u->power)){
            u->analog_armed=false;desktop.down=false;u->touch_held=false;u->wait_release=true;
        }else if(!u->touch_online){
            u->analog_armed=false;desktop.down=false;u->touch_held=false;u->wait_release=true;
            if((uint32_t)(ms-u->touch_retry_at)>=5000u){
                myy_s31_stream_cancel();u->touch_retry_at=ms;u->touch_online=myy_touch_retry();u->bad=0;
                esp_rom_printf("MYYK TOUCH RETRY online=%u\\n",(unsigned)u->touch_online);
                ms=myy_ui_clock_update(&u->clock,myy_s31_wall_cycles());
            }
        }else if(!myy_touch_due(ms,u->touch_poll,u->touch_held,myy_touch_irq_hint())){
            u->touch_skips++; /* no synthetic release or error */
        }else if(profiled_touch_read(u,&t)){
            u->samples++;u->bad=0;u->touch_held=t.down;
            if(t.down||desktop.down)u->manual_last=ms;
            if(state!=MYY_RENDER_EMPTY)u->busy_samples++;
            if(!t.down){t.x=u->last.x;t.y=u->last.y;}else u->last=t;
#if MYY_NORMAL_PLAYER
            /* Never select a song from a row whose new page has not finished
             * rendering. The next fresh tap after render completion is valid. */
            if(MYY_DESKTOP_MODE&&t.down&&!desktop.down&&desktop.app==DESK_MUSIC&&desktop.list_open){
                unsigned hit=desk_normal_hit(&desktop,(int)t.x,(int)t.y);
                if(hit>=N_ROW0&&hit<=N_ROW3&&(state!=MYY_RENDER_EMPTY||!u->desk_submitted.list_open||u->desk_submitted.list_base!=desktop.list_base||u->desk_submitted.list_count!=desktop.list_count))u->wait_release=true;
            }
#endif
            if(u->wait_release){if(!t.down)u->wait_release=false;}
            else if(MYY_DESKTOP_MODE){unsigned ev=myy_desktop_update(&desktop,t,ms);
                if(ev){u->events++;u->opens+=ev==DESK_OPEN;u->backs+=ev==DESK_BACK;u->accents+=ev==DESK_ACCENT;
#if MYY_NORMAL_PLAYER
                    if(ev==DESK_TONE||ev==DESK_PREV||ev==DESK_NEXT||ev==DESK_PICK){
                        media_request=ev==DESK_PICK?MEDIA_PICK:ev==DESK_PREV?MEDIA_PREV:ev==DESK_NEXT?MEDIA_NEXT:MEDIA_PLAY;
                    }else if(ev==DESK_SEEK)media_request=MEDIA_SEEK;
                    else if(ev==DESK_FILTER){
                        media_filter=desktop.dac_filter;
                        bool ok=myy_s31_dac_set_filter(media_filter);
                        esp_rom_printf("MYYK DAC FILTER=%u NAME=%s RESULT=%s\n",media_filter,myy_dac_filter_name(media_filter),ok?"PASS":"FAIL");
                    }else if(ev==DESK_GAIN){
                        media_gain=desktop.hp_gain;
                        myy_s31_dac_set_gain(media_gain);
                        esp_rom_printf("MYYK DAC GAIN_MODE=%u NAME=%s (NEXT_OPEN)\n",media_gain,myy_dac_gain_name(media_gain));
                    }else if(ev==DESK_EQ){
                        media_eq=desktop.eq_preset;
                        myy_s31_dsp_set_eq(media_eq);
                        esp_rom_printf("MYYK DSP EQ=%u\n",media_eq);
                    }else if(ev==DESK_BAL){
                        media_balance=desktop.balance;
                        myy_s31_dsp_set_balance(media_balance);
                        esp_rom_printf("MYYK DSP BAL=%u\n",media_balance);
                    }
                    else if(ev==DESK_BACK||ev==DESK_OPEN)u->analog_armed=false;
#else
                    if(ev==DESK_TONE){
                        if(myy_s31_stream_state()!=2u||!u->dac_prepared||!u->i2s_qualified||!desktop.volume){
                            u->analog_armed=false;
                            esp_rom_printf("MYYK ANALOG BLOCKED suite=%u prepared=%u qualified=%u level=%u\n",myy_s31_stream_state(),(unsigned)u->dac_prepared,(unsigned)u->i2s_qualified,desktop.volume);
                        }else if(!myy_tone_confirm(u->analog_armed,ms,u->analog_at)){
                            u->analog_at=ms;u->analog_armed=true;
                            esp_rom_printf("MYYK ANALOG ARMED SLOT=%u; dummy load only; tap TEST TONE again within 10s\n",u->analog_channel);
                        }else{
                            u->analog_armed=false;
                            if(myy_s31_tone_run(desktop.volume,u->analog_channel))u->analog_channel=(u->analog_channel+1u)%3u;
                            else u->dac_prepared=myy_s31_dac_is_ready();
                            u->wait_release=true;
                        }
                    }else if(ev==DESK_BACK||ev==DESK_OPEN)u->analog_armed=false;
#endif
                }
            }else{
            unsigned ev=myy_wm_update(&wm,t,ms);
            if(ev){u->events++;if(ev==MYY_WM_DRAG)u->moves++;
                if(ev==MYY_WM_RAISE)wm_raises++;
                if(ev==MYY_WM_HIDE)wm_hides++;
                if(ev==MYY_WM_SHOW)wm_shows++;
            }}
        }else{
            u->analog_armed=false;u->errors++;u->bad++;
            if(u->bad==100){desktop.down=false;myy_wm_cancel(&wm,ms);esp_rom_printf("MYYK UI TOUCH READ WARN consecutive=%u total=%u\n",u->bad,u->errors);}
        }
        if(!resident_audio_checkpoint(u))return false;
        if(!u->key_pmu&&(uint32_t)(ms-u->key_retry_at)>=5000u){
            myy_s31_stream_cancel();
            u->key_retry_at=ms;
            unsigned stale=0;
            u->key_pmu=myy_keys_hw_init()&&myy_keys_hw_irq(&stale);
            if(u->key_pmu){
                /* Discard accumulated edges; no synthetic shutdown event. */
                myy_keys_init(&u->keys,myy_keys_hw_down(),ms);
                if((stale&3u)==2u){u->keys.up=true;u->keys.initial=true;}
            }
            esp_rom_printf("MYYK KEY RETRY online=%u\\n",(unsigned)u->key_pmu);
        }
        ms=myy_ui_clock_update(&u->clock,myy_s31_wall_cycles());
        if(myy_input_due(ms,u->key_poll,MYY_KEY_GPIO_MS)){
            u->key_poll=ms;unsigned irq=0;bool raw=myy_keys_hw_down();
            bool irq_ok=true;
            if(u->key_pmu){
                if(myy_pmu_due(ms,u->pmu_poll,u->keys.up||u->keys.down||raw)){
                    u->pmu_poll=ms;u->pmu_reads++;irq_ok=profiled_key_irq(u,&irq);
                }else u->pmu_skips++;
            }
            if(!irq_ok){u->key_errors++;u->key_pmu=false;u->key_retry_at=ms;myy_keys_init(&u->keys,myy_keys_hw_down(),ms);irq=0;} /* discard held PMU state on bus failure */
            unsigned key=myy_keys_step_for(&u->keys,irq,raw,ms,u->power.asleep?900u:1200u);
            if(ms<1200u){if(u->keys.up||u->keys.down)u->keys.initial=true;key=0;}
            if(key){u->key_events++;u->manual_last=ms;
                if(MYY_DESKTOP_MODE){
                    unsigned action=myy_power_key(&u->power,key);
                    if(action==POWER_SHUTDOWN){
#if MYY_NORMAL_PLAYER
#if MYY_PERSIST_FLASH
                        persist_sample();
#endif
                        media_request=media_skip_req=MEDIA_NONE;media_skip_left=0;track_started=false;
#endif
                        myy_s31_stream_cancel();
#if MYY_PERSIST_FLASH && MYY_NORMAL_PLAYER
                        persist_commit(true);
#endif
                        unsigned status=u->key_pmu?myy_power_hw_status():0;
                        if(status!=1){u->power.shutdown=false;u->power.target=u->power.asleep;esp_rom_printf("MYYK POWER OFF BLOCKED status=%u (2=USB,0=unknown)\n",status);}
                    }else if(action==POWER_VOLUME){
#if MYY_WAV_PLAYER && MYY_NORMAL_PLAYER
                        if((myy_s31_wav_active()||myy_s31_source_seeking())&&key==KEY_DOWN_LONG){myy_s31_source_pause();}
                        else if(key==KEY_UP_SHORT||key==KEY_DOWN_SHORT){
                            if(key==KEY_UP_SHORT&&media_level<MYY_TONE_MAX_LEVEL)media_level++;
                            if(key==KEY_DOWN_SHORT&&media_level)media_level--;
                            if(myy_s31_source_analog_active()||myy_s31_source_seeking())myy_s31_source_set_level(media_level);
                            myy_desktop_key(&desktop,key,ms);desktop.volume=media_level;
                        }
#elif MYY_WAV_PLAYER
                        if((myy_s31_wav_active()||myy_s31_source_seeking())&&key==KEY_DOWN_LONG){myy_s31_source_pause();}
                        else if(myy_s31_source_analog_active()||myy_s31_source_seeking()){
                            unsigned v=myy_s31_source_level_now();
                            if(key==KEY_UP_SHORT&&v<10u)v++;
                            if(key==KEY_DOWN_SHORT&&v)v--;
                            myy_s31_source_set_level(v);myy_desktop_key(&desktop,key,ms);desktop.volume=v;
                        }else myy_desktop_key(&desktop,key,ms);
#else
                        myy_desktop_key(&desktop,key,ms);
#endif
                    }
                    else if(action==POWER_MEDIA){
#if MYY_WAV_PLAYER
#if MYY_NORMAL_PLAYER
                        media_request=key==KEY_UP_SHORT?MEDIA_PLAY:key==KEY_DOWN_LONG?MEDIA_STOP:MEDIA_NEXT;
#else
                        if(myy_s31_wav_active()){
                            if(key==KEY_UP_SHORT)myy_s31_source_pause();else myy_s31_stream_cancel();
                        }else if(key==KEY_UP_SHORT&&myy_s31_stream_state()==2u)source_replay=true;else
#endif
#endif
                        if(!MYY_NORMAL_PLAYER)esp_rom_printf("MYYK POWER MEDIA KEY=%u NOT LINKED\n",key);
                    }
                }else myy_desktop_key(&desktop,key,ms);
                esp_rom_printf("MYYK KEY EVENT=%u TONE_LEVEL=%u\n",key,desktop.volume);
            }
        }
        if(!resident_audio_checkpoint(u))return false;
        /* Exercise existing desktop transitions only when the user is idle.
         * Synthetic animation counts are separate from physical touch events. */
        if(!MYY_NORMAL_PLAYER&&MYY_AUDIO_AUTO_UI&&MYY_DESKTOP_MODE&&myy_s31_stream_state()==1u&&
           !myy_power_blocked(&u->power)&&!desktop.down&&!desktop.key&&
           (uint32_t)(ms-u->manual_last)>=2000u&&(uint32_t)(ms-u->stress_last)>=800u&&
           !myy_desktop_animating(&desktop,ms)){
            u->stress_last=ms;
            if(desktop.app==DESK_HOME){desktop.app=DESK_SETTINGS;myy_glass_target(&desktop.anim,255,ms);}
            else myy_glass_target(&desktop.anim,0,ms);
            u->stress_events++;
        }
        myy_wm_tick(&wm,ms);
        myy_wm_scene latest=myy_wm_snapshot(&wm);
#if MYY_NORMAL_PLAYER
        media_view_refresh();
#endif
        myy_desktop_scene desk_latest=myy_desktop_snapshot(&desktop,ms);
        if(MYY_DESKTOP_MODE){
            if(state==MYY_RENDER_EMPTY&&!u->power.inflight){
                if(u->power.target!=u->power.asleep){
                    power_scene=desk_latest;power_scene.key=0;desktop.key=0;desktop.down=false;
                    u->panel_at=ms;
                    unsigned job=myy_power_begin(&u->power);
                    atomic_store_explicit(&panel_job,job,memory_order_release);myy_s31_idle_kick_render();
                }else if(u->power.shutdown&&u->power.asleep){
                    esp_rom_printf("MYYK POWER OFF REQUEST AXP2101 0x10[0]\n");
                    myy_s31_dac_hold_reset(); /* Bounded tone has already shut HP/ASP down. */
                    bool ok=myy_power_hw_off();
                    /* If power actually went away, execution stops. If still alive,
                     * allow keys/wake again, never retry blindly. */
                    esp_rom_delay_us(300000);
                    u->power.shutdown=false;
                    myy_rwdt_feed();
                    if(u->dac_prepared)u->dac_prepared=myy_s31_dac_prepare();
                    myy_rwdt_feed();
                    esp_rom_printf("MYYK POWER OFF STILL ALIVE ack=%u; both keys wake\n",(unsigned)ok);
                }
            }
            if(!myy_power_blocked(&u->power)&&myy_desktop_dirty(u->desk_submitted,desk_latest)){
                if(myy_desktop_submit(&render_mail,desk_latest,ms)){u->desk_submitted=desk_latest;u->issued++;u->issued_ms=ms;myy_s31_idle_kick_render();}
                else if(myy_desktop_dirty(desk_before,desk_latest))u->coalesced++;
            }
        }else if(myy_wm_dirty(u->submitted,latest)){
            if(myy_render_submit(&render_mail,latest,ms)){u->submitted=latest;u->issued++;u->issued_ms=ms;myy_s31_idle_kick_render();}
            else if(myy_wm_dirty(before,latest))u->coalesced++;
        }
        ms=myy_ui_clock_update(&u->clock,myy_s31_wall_cycles());
        if((uint32_t)(ms-u->fed)>=250u){myy_rwdt_feed();u->fed=ms;}
        if(!resident_audio_checkpoint(u))return false;
        unsigned ss=myy_s31_stream_state();
        if(ss>=2u&&ss!=u->stream_reported){
            esp_rom_printf("MYYK STREAM CONCURRENT state=%u samples=%u events=%u render_completed=%u screen_asleep=%u key_events=%u auto_transitions=%u\n",ss,u->samples,u->events,u->completed,(unsigned)u->power.asleep,u->key_events,u->stress_events);
            u->stream_reported=ss;
            u->dac_prepared=myy_s31_dac_is_ready();
        }
        /* Periodic diagnostics are sliced across root turns. Do not delay
         * a user request, seek, or automatic successor with an idle report. */
        bool report_idle=ss!=1u;
#if MYY_NORMAL_PLAYER
        report_idle=report_idle&&!track_started&&!media_request&&!media_skip_req&&!myy_s31_source_seeking();
#endif
        unsigned report_step=myy_input_report_take(report_idle,ms,&u->reported,&u->report_phase,29u);
        if(report_step){
            uint32_t report_begin=myy_s31_wall_cycles();
            switch(report_step){
            case 29u: { esp_rom_printf("MYYK UI ALIVE ms=%u samples=%u errors=%u events=%u moves=%u bad=%u\n",ms,u->samples,u->errors,u->events,u->moves,u->bad); break; }
            case 2u: { esp_rom_printf("MYYK UI DAMAGE TOTAL flush=%u expanded=%u\n",u->stats.flush,u->stats.expanded); break; }
            case 3u: { esp_rom_printf("MYYK TE enabled=%u edges=%u misses=%u fallback=%u period=%u\n",u->stats.enabled,u->stats.edges,u->stats.misses,u->stats.fallback,u->stats.period); break; }
            case 4u: { esp_rom_printf("MYYK TE BATCH merged=%u split=%u max_cycles=%u over_period=%u\n",u->stats.merged,u->stats.split,u->stats.batch_max,u->stats.over_period); break; }
            case 5u: { esp_rom_printf("MYYK TE SCAN planned=%u unfit=%u late=%u overrun=%u phase_max=%u budget_max=%u\n",u->stats.planned,u->stats.unfit,u->stats.late,u->stats.overrun,u->stats.phase_max,u->stats.budget_max); break; }
            case 6u: { if(MYY_DESKTOP_MODE)esp_rom_printf("MYYK DESKTOP app=%u progress=%u accent=%u opens=%u backs=%u accents=%u frames=%u render_max_cycles=%u\n",desk_latest.app,desk_latest.progress,desk_latest.accent,u->opens,u->backs,u->accents,u->stats.frames,u->stats.render_max);
            else {esp_rom_printf("MYYK WM frames=%u top=%u raise=%u hide=%u show=%u dual=%u\n",u->stats.frames,latest.top,wm_raises,wm_hides,wm_shows,u->stats.dual);
            esp_rom_printf("MYYK WM SCALE=%u/%u ALPHA=%u/%u render_max_cycles=%u\n",latest.view[0].scale,latest.view[1].scale,latest.view[0].alpha,latest.view[1].alpha,u->stats.render_max); } break; }
            case 7u: { esp_rom_printf("MYYK TOUCH STATUS online=%u\\n",(unsigned)u->touch_online); break; }
            case 8u: { esp_rom_printf("MYYK KEYS pmu=%u up=%u down=%u events=%u errors=%u vol=%u\n",(unsigned)u->key_pmu,(unsigned)u->keys.up,(unsigned)u->keys.down,u->key_events,u->key_errors,desktop.volume); break; }
            case 9u: { esp_rom_printf("MYYK POWER asleep=%u target=%u pending=%u shutdown=%u\n",(unsigned)u->power.asleep,(unsigned)u->power.target,(unsigned)u->power.inflight,(unsigned)u->power.shutdown); break; }
            case 10u: { u->dac_prepared=myy_s31_dac_is_ready();
            esp_rom_printf("MYYK AUDIO prepared=%u i2s_qualified=%u playback=0 HP=OFF ASP=OFF\n",(unsigned)u->dac_prepared,(unsigned)u->i2s_qualified); break; }
            case 11u: { esp_rom_printf("MYYK UI SMP issued=%u completed=%u coalesced=%u input_while_busy=%u job_max_cycles=%u\n",u->issued,u->completed,u->coalesced,u->busy_samples,u->stats.job_max); break; }
            case 12u: { esp_rom_printf("MYYK RESIDENT CORE0 AUDIO_RUN=%u UI_RUN=%u CHECKPOINT=%u AUDIO_MAX_GAP=%u AUDIO_MAX_WALL=%u UI_MAX_WALL=%u FAIL=%u\n",u->sched.task[u->audio_id].runs,u->sched.task[u->ui_id].runs,u->sched.checkpoints,u->sched.task[u->audio_id].max_gap,u->sched.task[u->audio_id].max_wall,u->sched.task[u->ui_id].max_wall,u->sched.task[u->audio_id].failures+u->sched.task[u->ui_id].failures); break; }
            case 13u: { esp_rom_printf("MYYK RESIDENT CORE1 RENDER_RUN=%u MAX_WALL=%u FAIL=%u\n",atomic_load_explicit(&resident_render_runs,memory_order_relaxed),atomic_load_explicit(&resident_render_max,memory_order_relaxed),atomic_load_explicit(&resident_render_fail,memory_order_acquire)); break; }
            case 14u: { unsigned c0=atomic_load_explicit(&prof_core0,memory_order_relaxed),c1=atomic_load_explicit(&prof_core1,memory_order_relaxed),a0=atomic_load_explicit(&prof_core0_active,memory_order_relaxed);
            unsigned p1=atomic_load_explicit(&prof_core1_peak,memory_order_relaxed);
            esp_rom_printf("MYYK CPU PROFILE CORE0_SERVICE_PM=%u CORE1_SERVICE_PM=%u LAST_ACTIVE_CORE0_PM=%u CORE1_PEAK_PM=%u VALID_MASK=%u WINDOW=APPROX_1S SCOPE=ROOT_CALLBACK_WALL_NOT_IDLE_RESIDENCY\n",c0?c0-1u:0,c1?c1-1u:0,a0?a0-1u:0,p1?p1-1u:0,(c0?1u:0)|(c1?2u:0)|(a0?4u:0)|(p1?8u:0)); break; }
            case 15u: { esp_rom_printf("MYYK CPU SPLIT AUDIO_CALLBACK_PM=%u UI_CALLBACK_PM=%u LAST_ACTIVE_AUDIO_PM=%u LAST_ACTIVE_UI_PM=%u VALID=%u ACTIVE_VALID=%u SCOPE=EXCLUSIVE_CALLBACK_WALL_INCLUDES_IRQ_WAIT\n",prof_audio_pm,prof_input_pm,prof_audio_active_pm,prof_input_active_pm,(unsigned)prof_split_valid,(unsigned)prof_split_active_valid); break; }
            case 16u: { esp_rom_printf("MYYK UI BUS PROFILE TOUCH_PM=%u KEY_PM=%u OTHER_UI_PM=%u DELAY_PM=%u ACTIVE_TOUCH_PM=%u ACTIVE_KEY_PM=%u ACTIVE_OTHER_UI_PM=%u VALID=%u ACTIVE_VALID=%u TOUCH_BYTES=%u TOUCH_MAX_CYCLES=%u KEY_MAX_CYCLES=%u AUDIO_SKIP=%u SCOPE=WALL_DELAY_INCLUDES_WFI\n",
                prof_touch_pm,prof_key_pm,prof_ui_other_pm,prof_delay_pm,prof_touch_active_pm,prof_key_active_pm,prof_ui_other_active_pm,(unsigned)prof_bus_valid,(unsigned)prof_bus_active_valid,myy_touch_report_bytes(),u->touch_max,u->key_max,u->skipped_audio); break; }
            case 17u: { esp_rom_printf("MYYK INPUT SCHED TOUCH_READS=%u TOUCH_SKIP=%u PMU_READS=%u PMU_SKIP=%u TOUCH_MAX_GAP_MS=%u TOUCH_IDLE_MS=%u TOUCH_ACTIVE_MS=%u PMU_IDLE_MS=%u PMU_ACTIVE_MS=%u IRQ_HINT=GPIO45_LOW_FALLBACK\n",u->touch_reads,u->touch_skips,u->pmu_reads,u->pmu_skips,u->touch_gap_max,MYY_TOUCH_IDLE_MS,MYY_TOUCH_ACTIVE_MS,MYY_PMU_IDLE_MS,MYY_PMU_ACTIVE_MS); break; }
            case 18u: { extern void myy_input_i2c_report(void);myy_input_i2c_report(); break; }
            case 19u: { myy_s31_idle_report_step(0u); break; }
            case 20u: { myy_s31_idle_report_step(1u); break; }
            case 21u: { myy_s31_idle_report_step(2u); break; }
            case 22u: { myy_s31_idle_report_step(3u); break; }
            case 23u: { myy_s31_idle_report_step(4u); break; }
            case 24u: { myy_s31_idle_report_step(5u); break; }
            case 25u: { myy_s31_idle_report_step(6u); break; }
            case 26u: { myy_s31_idle_report_step(7u); break; }
            case 27u: { myy_s31_resident_stack_report(); break; }
            case 28u: { extern void myy_mem_report(void);myy_mem_report(); break; }
            case 1u: { esp_rom_printf("MYYK LATENCY ROOT MEDIA_MAX_US=%u SEEK_CTL_MAX_US=%u PERSIST_MAX_US=%u PRIME_MAX_US=%u AUDIO_MAX_US=%u UI_MAX_US=%u ASYNC_MAX_US=%u REPORT_MAX_US=%u SCOPE=LIFETIME_WALL\n",u->root_media_max/320u,u->root_seek_max/320u,u->root_persist_max/320u,u->root_prime_max/320u,u->root_audio_max/320u,u->root_ui_max/320u,u->root_async_max/320u,u->report_max/320u); break; }
            default: u->report_phase=0;break;
            }
            uint32_t report_elapsed=myy_s31_wall_cycles()-report_begin;
            if(report_elapsed>u->report_max)u->report_max=report_elapsed;
        }
        u->delay_us=(ss==1u?500u:(MYY_DESKTOP_MODE?(desktop.down||myy_desktop_animating(&desktop,ms)):(wm.down||myy_wm_animating(&wm)))?2000u:10000u);
        return true;
}
static void root_latency_max(uint32_t *max,uint32_t begin){
    uint32_t elapsed=myy_s31_wall_cycles()-begin;
    if(elapsed>*max)*max=elapsed;
}
bool myy_s31_ui_probe(void){
    bool touch_online=myy_touch_init();
    if(!touch_online)esp_rom_printf("MYYK TOUCH DEGRADED: continue DAC/I2S/APLL and desktop\\n");
    bool key_pmu=myy_keys_hw_init();
    extern void myy_input_i2c_qualify(bool,bool);myy_input_i2c_qualify(touch_online,key_pmu);
    myy_rwdt_feed();
    bool dac_prepared=myy_s31_dac_prepare(); /* Optional audio service: UI survives failure. */
    myy_rwdt_feed();
    extern bool myy_s31_i2s_probe(void);
    extern bool myy_s31_stream_start(void);
    bool i2s_qualified=dac_prepared&&myy_s31_i2s_probe();
    esp_rom_printf(MYY_RELEASE_STAMP " STAGE=QUAL AUDIO_FIXTURE=OFF I2S=%u\n",(unsigned)i2s_qualified);
    dac_prepared=myy_s31_dac_is_ready();
    myy_rwdt_feed();
    myy_wm_init(&wm);scene=myy_wm_snapshot(&wm);
    myy_desktop_init(&desktop);desktop_scene=myy_desktop_snapshot(&desktop,0);
    if(!ui_glass_init()||!ui_fast_verify())return false;
    fast_scene=myy_wm_fast_prepare(&scene);
    if(!ui_full(true))return false;
    te_gpio_init();te_enabled=te_qualify();
    myy_rwdt_feed();
    myy_render_stats stats=render_stats();
    myy_wm_scene submitted=scene;
    myy_desktop_scene desk_submitted=desktop_scene;
    unsigned opens=0,backs=0,accents=0;
    atomic_store_explicit(&render_start_flag,1,memory_order_release);
    uint32_t start=cycles();
    while(!atomic_load_explicit(&render_online,memory_order_acquire)){
        if((uint32_t)(cycles()-start)>300000000u){esp_rom_printf("MYYK UI CORE1 ONLINE TIMEOUT\n");return false;}
        esp_rom_delay_us(100);
    }
    if(MYY_DESKTOP_MODE)esp_rom_printf("MYYK DESKTOP READY: square 460x460; touch unchanged; physical keys + panel power\n");
    else esp_rom_printf("MYYK UI READY: Core0 input / Core1 render+TE+DMA; drag either card\n");
    unsigned samples=0,errors=0,events=0,moves=0,bad=0,issued=0,completed=0,coalesced=0,busy_samples=0;
    myy_touch last={0};myy_ui_clock clock;
    myy_ui_clock_init(&clock,myy_s31_wall_cycles());
    uint32_t fed=0,reported=0,issued_ms=0,key_poll=0;
    unsigned stale_irq=0;if(key_pmu&&!myy_keys_hw_irq(&stale_irq))key_pmu=false;
    uint32_t touch_retry_at=0,key_retry_at=0;
    myy_keys keys;myy_keys_init(&keys,myy_keys_hw_down(),0);
    if((stale_irq&3u)==2u){keys.up=true;keys.initial=true;}
    unsigned key_events=0,key_errors=0;
    myy_power power={0};uint32_t panel_at=0;bool wait_release=false;
    uint32_t stress_last=0,manual_last=0;unsigned stress_events=0;
    unsigned stream_reported=0,analog_channel=0;
    bool analog_armed=false;uint32_t analog_at=0;
    static resident_ui u;
    u=(resident_ui){
        .touch_online=touch_online,
        .key_pmu=key_pmu,
        .dac_prepared=dac_prepared,
        .i2s_qualified=i2s_qualified,
        .stats=stats,
        .submitted=submitted,
        .desk_submitted=desk_submitted,
        .opens=opens,
        .backs=backs,
        .accents=accents,
        .samples=samples,
        .errors=errors,
        .events=events,
        .moves=moves,
        .bad=bad,
        .issued=issued,
        .completed=completed,
        .coalesced=coalesced,
        .busy_samples=busy_samples,
        .last=last,
        .clock=clock,
        .fed=fed,
        .reported=reported,
        .issued_ms=issued_ms,
        .key_poll=key_poll,
        .touch_retry_at=touch_retry_at,
        .key_retry_at=key_retry_at,
        .keys=keys,
        .key_events=key_events,
        .key_errors=key_errors,
        .power=power,
        .panel_at=panel_at,
        .wait_release=wait_release,
        .stress_last=stress_last,
        .manual_last=manual_last,
        .stress_events=stress_events,
        .stream_reported=stream_reported,
        .analog_channel=analog_channel,
        .analog_armed=analog_armed,
        .analog_at=analog_at,
    };
    nr_init(&u.sched,cycles);
    int audio=nr_add(&u.sched,0,resident_audio_step,0);
    int input=nr_add(&u.sched,1,resident_ui_step,&u);
    if(audio<0||input<0){myy_s31_stream_cancel();return false;}
    u.audio_id=(unsigned)audio;u.ui_id=(unsigned)input;
#if defined(MYY_SD_RESIDENT) && MYY_SD_RESIDENT && defined(MYY_NATIVE_PREEMPT_PROBE) && MYY_NATIVE_PREEMPT_PROBE
    bool storage_more=true;
    int storage=nr_add(&u.sched,2,resident_storage_step,&storage_more);
    if(storage<0)storage_more=false; /* storage optional; do not cancel audio */
#endif
    esp_rom_printf("MYYK RESIDENT READY CORE0=AUDIO,UI CORE1=RENDER MODE=SAFE_POINT\n");
    extern void myy_s31_audio_mem_profile(void);
    myy_s31_audio_mem_profile();
    esp_rom_printf("MYYK MEM DISPLAY PSRAM_FRAMES=%u PSRAM_PATCH=%u PSRAM_RECT=%u PSRAM_GLASS=%u SRAM_DESC=%u SRAM_TILE=%u\n",
        (unsigned)sizeof(frames),(unsigned)sizeof(ui_patch),(unsigned)sizeof(rect_wire),(unsigned)(sizeof(glass_bg)+sizeof(glass_cache)+sizeof(glass_low)+sizeof(glass_scratch)),(unsigned)sizeof(descs),(unsigned)sizeof(glass_tile));
    /* Start only after desktop/render core are online; DAC remains muted. */
#if defined(MYY_SD_RESIDENT) && MYY_SD_RESIDENT && defined(MYY_NATIVE_PREEMPT_PROBE) && MYY_NATIVE_PREEMPT_PROBE && MYY_SD_AUDIO_OVERLAP
    if(!MYY_NORMAL_PLAYER&&storage_more&&u.dac_prepared&&u.i2s_qualified){
        storage_sched=&u.sched;storage_audio_id=u.audio_id;
        storage_overlap=(st_overlap){0};storage_overlap_reported=storage_overlap_ok=false;
        storage_overlap_mode=myy_s31_storage_prepare();
        if(!storage_overlap_mode){storage_more=false;esp_rom_printf("MYYK STORAGE AUDIO OVERLAP RESULT=SKIP REASON=PREPARE\n");}
    }
#endif
#if MYY_NORMAL_PLAYER
    storage_more=false;
    bool normal_ready=u.dac_prepared&&u.i2s_qualified&&myy_s31_storage_normal()&&myy_s31_source_normal_ready();
    esp_rom_printf(MYY_RELEASE_STAMP " STAGE=READY NORMAL=%u\n",(unsigned)normal_ready);
#ifdef ESP_PLATFORM
    extern void myy_boot_reset_report(void);
    myy_boot_reset_report(); /* repeat the early capture for late serial attach */
#endif
    esp_rom_printf("MYYK NORMAL PLAYER RESULT=%s AUDIO_LONG_SUITE=SKIP THREAD_POST_SUITE=SKIP AUTO_PLAY=OFF\n",normal_ready?"READY":"DISABLED");
#else
    if(u.dac_prepared&&u.i2s_qualified){
        esp_rom_printf("MYYK AUDIO SUITE START; interact with desktop or leave automatic stress running; TEST TONE locked until suite PASS\n");
        if(!myy_s31_stream_start())u.dac_prepared=myy_s31_dac_is_ready();
    }
#endif
    myy_profile_window profile={0};myy_profile_init(&profile,myy_s31_wall_cycles(),u.sched.root_wall_cycles);
    uint64_t audio_prev=u.sched.task[u.audio_id].own_wall_cycles,ui_prev=u.sched.task[u.ui_id].own_wall_cycles;
    uint64_t touch_prev=0,key_prev=0,delay_prev=0;
    bool window_active=myy_s31_stream_state()==1u;
#if MYY_WAV_PLAYER
    extern bool myy_s31_wav_start(void);
    extern unsigned myy_s31_wav_idle_cap(void);
    bool wav_attempted=false;
#endif
#if MYY_WAV_PLAYER && MYY_NORMAL_PLAYER
    extern bool myy_s31_wide_ui_admit(uint32_t,uint32_t);
    uint32_t root_ui_last=myy_s31_wall_cycles();
#endif
    for(;;){
        uint32_t root_begin=myy_s31_wall_cycles();
#if MYY_WAV_PLAYER && MYY_NORMAL_PLAYER
        if(myy_sd_resident_async_poll()==MYY_SD_AHEAD_ERROR)myy_s31_source_ahead_fault();
        root_latency_max(&u.root_async_max,root_begin);
#endif
        unsigned active_before=myy_s31_stream_state();
        bool ui_due=true;
#if MYY_WAV_PLAYER && MYY_NORMAL_PLAYER
        uint32_t ui_now=myy_s31_wall_cycles();
        ui_due=myy_s31_wide_ui_admit(ui_now,root_ui_last);
        if(ui_due)root_ui_last=ui_now;
#endif
        bool root_ok=!ui_due||nr_post(&u.sched,u.ui_id);
        root_begin=myy_s31_wall_cycles();
        if(root_ok&&active_before==1u)root_ok=nr_post(&u.sched,u.audio_id)&&nr_run(&u.sched)==1;
        root_latency_max(&u.root_audio_max,root_begin);
        root_begin=myy_s31_wall_cycles();
        if(root_ok&&ui_due)root_ok=nr_run(&u.sched)==1;
        if(ui_due)root_latency_max(&u.root_ui_max,root_begin);
        if(!root_ok){myy_s31_stream_cancel();esp_rom_printf("MYYK RESIDENT CORE0 FAIL\n");return false;}
        if(active_before!=1u)u.skipped_audio++;
        if(!MYY_NORMAL_PLAYER)myy_thread_audio_window(myy_s31_stream_384_progress());
        uint32_t cap=myy_thread_poll(0,!MYY_NORMAL_PLAYER&&myy_s31_stream_state()==2u);
#if defined(MYY_SD_RESIDENT) && MYY_SD_RESIDENT && defined(MYY_NATIVE_PREEMPT_PROBE) && MYY_NATIVE_PREEMPT_PROBE
        /* In overlap mode qualification is done before starting audio. Only
         * the verified 384k window may run storage, with nested audio safe points. */
#if MYY_SD_AUDIO_OVERLAP
        if(storage_overlap_mode){
            uint32_t progress=myy_s31_stream_384_progress();
            if(storage_more&&progress>=SO_START&&progress<SO_LIMIT){
                if(!nr_post(&u.sched,(unsigned)storage)||nr_run(&u.sched)!=1){storage_overlap.bad=true;storage_overlap_finish(false);storage_more=false;}
                if(storage_more&&(!cap||cap>1000u))cap=1000u;
            }else if(storage_more&&(progress>=SO_LIMIT||(!progress&&storage_overlap.live)||myy_s31_stream_state()!=1u)){
                storage_overlap.bad=true;storage_overlap_finish(false);storage_more=false;
            }
            if(storage_overlap_reported&&myy_s31_stream_state()!=1u){
                if(myy_s31_stream_state()!=2u)myy_s31_storage_abort();
                myy_s31_storage_report();storage_overlap_log();
                esp_rom_printf("MYYK STORAGE AUDIO CONCURRENT RESULT=%s OVERLAP=%s AUDIO_SUITE=%s SCOPE=FULL_FILE_384K WRITE=0\n",storage_overlap_ok&&myy_s31_stream_state()==2u?"PASS":"FAIL",storage_overlap_ok?"PASS":"FAIL",myy_s31_stream_state()==2u?"PASS":"FAIL");
                storage_overlap_mode=false;
            }
        }else
#endif
        if(storage_more&&myy_s31_stream_state()==2u&&myy_native_preempt_storage_ready()){
            if(!nr_post(&u.sched,(unsigned)storage)||nr_run(&u.sched)!=1)storage_more=false;
            if(storage_more&&(!cap||cap>1000u))cap=1000u;
        }
#endif
#if MYY_WAV_PLAYER
#if MYY_NORMAL_PLAYER
        if(normal_ready&&!u.power.shutdown){
            root_begin=myy_s31_wall_cycles();media_poll();root_latency_max(&u.root_media_max,root_begin);
            if(!myy_s31_wav_active()&&!myy_s31_source_seeking()&&myy_s31_stream_state()!=1u&&myy_sd_resident_async_recover_idle()){
                /* Remounted same verified volume. Revalidate cached catalog
                 * through the existing boot path before accepting new requests. */
                catalog_started=false;catalog_reported=false;track_started=false;catalog.done=false;
#if MYY_PERSIST_FLASH
                persist_verify_pending=false;persist_catalog_pending=false;
#endif
                media_request=media_skip_req=MEDIA_NONE;media_skip_left=0;
                esp_rom_printf("MYYK LIBRARY RECOVER REVALIDATE=1 AUTO_PLAY=0\n");
            }
            if((!catalog.done||media_skip_req)&&(!cap||cap>1000u))cap=1000u;
            if(ui_due){ /* display snapshots need only UI-rate service */
            desktop.media_progress=(myy_s31_source_progress()/10u)*10u;
            desktop.media_seconds=myy_s31_source_seconds();desktop.media_duration=myy_s31_source_duration();desktop.media_seekable=myy_s31_wav_active()||myy_s31_source_seeking();
#if MYY_PERSIST_FLASH
            if(!desktop.media_seekable&&catalog.done&&!catalog.error){desktop.media_progress=persist_pos;desktop.media_seconds=persist_seconds;desktop.media_duration=persist_duration;}
#endif
            desktop.media_state=!catalog.done?3u:myy_s31_source_seeking()?4u:myy_s31_wav_active()?(myy_s31_source_paused()?2u:1u):0u;
            media_view_refresh();
            }
#if MYY_PERSIST_FLASH
            root_begin=myy_s31_wall_cycles();persist_idle_tick();root_latency_max(&u.root_persist_max,root_begin);
#endif
            root_begin=myy_s31_wall_cycles();media_prime_idle();root_latency_max(&u.root_prime_max,root_begin);
        }
#endif
        if(!MYY_NORMAL_PLAYER&&(!wav_attempted||source_replay)&&!storage_more&&myy_s31_stream_state()==2u&&myy_native_preempt_storage_ready()){
            wav_attempted=true;source_replay=false;
            if(myy_s31_wav_start()&&myy_s31_source_analog_active())desktop.volume=myy_s31_source_level_now();
        }
        root_begin=myy_s31_wall_cycles();myy_s31_source_control_poll();root_latency_max(&u.root_seek_max,root_begin);
#if MYY_NORMAL_PLAYER
        if(normal_ready&&!u.power.shutdown){
            root_begin=myy_s31_wall_cycles();media_prime_active();root_latency_max(&u.root_prime_max,root_begin);
            root_begin=myy_s31_wall_cycles();
            if(myy_sd_resident_async_poll()==MYY_SD_AHEAD_PENDING&&(!cap||cap>100u))cap=100u;
            root_latency_max(&u.root_async_max,root_begin);
        }
#endif
        unsigned wav_cap=myy_s31_wav_idle_cap();if(wav_cap&&(!cap||cap>wav_cap))cap=wav_cap;
#endif
        uint32_t delay_start=myy_s31_wall_cycles();
        myy_s31_idle_wait(cap&&cap<u.delay_us?cap:u.delay_us,myy_s31_stream_state()!=1u,false);
        u.delay_wall+=(uint32_t)(myy_s31_wall_cycles()-delay_start);
        unsigned active_after=myy_s31_stream_state();
        window_active=window_active&&active_before==1u&&active_after==1u;
        unsigned value;uint32_t stamp=myy_s31_wall_cycles(),span=stamp-profile.start;
        myy_s31_idle_sample(stamp);
        if(span>=320000000u){
            if(!myy_s31_resident_stack_sample()||atomic_load_explicit(&resident_render_fail,memory_order_acquire)){myy_s31_stream_cancel();esp_rom_printf("MYYK RESIDENT STACK_OR_RENDER FAIL\n");myy_s31_scheduler_fault_report();return false;}
            uint64_t aa=u.sched.task[u.audio_id].own_wall_cycles,uu=u.sched.task[u.ui_id].own_wall_cycles;
            uint64_t da=aa-audio_prev,du=uu-ui_prev;
            audio_prev=aa;ui_prev=uu;
            uint64_t dt=u.touch_wall-touch_prev,dk=u.key_wall-key_prev,dd=u.delay_wall-delay_prev;
            touch_prev=u.touch_wall;key_prev=u.key_wall;delay_prev=u.delay_wall;
            prof_bus_valid=dt+dk<=du&&du<=span&&dd<=span&&da+du+dd<=span;
            if(prof_bus_valid){
                prof_touch_pm=myy_profile_permille(dt,span);prof_key_pm=myy_profile_permille(dk,span);
                prof_ui_other_pm=myy_profile_permille(du-dt-dk,span);prof_delay_pm=myy_profile_permille(dd,span);
                if(window_active){prof_touch_active_pm=prof_touch_pm;prof_key_active_pm=prof_key_pm;prof_ui_other_active_pm=prof_ui_other_pm;prof_bus_active_valid=true;}
            }
            prof_split_valid=da+du<=span;
            if(prof_split_valid){
                prof_audio_pm=myy_profile_permille(da,span);prof_input_pm=myy_profile_permille(du,span);
                if(window_active){prof_audio_active_pm=prof_audio_pm;prof_input_active_pm=prof_input_pm;prof_split_active_valid=true;}
            }
        }
        if(myy_profile_sample(&profile,stamp,u.sched.root_wall_cycles,320000000u,&value)){
            atomic_store_explicit(&prof_core0,value+1u,memory_order_relaxed);
            if(window_active)atomic_store_explicit(&prof_core0_active,value+1u,memory_order_relaxed);
        }
        if(span>=320000000u)window_active=active_after==1u;
    }
}
