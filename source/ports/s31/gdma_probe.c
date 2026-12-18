/* Native AXI GDMA, channel pair 0, exclusive early boot diagnostic.
 * No RTOS/heap/driver calls. SDK register definitions and DMA descriptor layout.
 * One owner, core1 still parked. No access to source/dest while DMA active. */
#include <stdint.h>
#include <stdbool.h>
#include "soc/soc.h"
#include "soc/axi_dma_reg.h"
#include "soc/cache_reg.h"
#include "soc/hp_sys_clkrst_reg.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define EXTERNAL EXT_RAM_BSS_ATTR
#else
#define EXTERNAL __attribute__((section(".ext_ram.bss.myy")))
#endif
#define CACHE_MAP_L1_DCACHE (1u<<4)
extern uint32_t Cache_Get_L1_DCache_Line_Size(void);
extern int esp_rom_printf(const char *,...);
#define FENCE() __asm__ volatile("fence iorw,iorw":::"memory")
#define OWNER (1u<<31)
#define EOF_BIT (1u<<30)
#define ERR_EOF (1u<<28)
#define LEN_MASK 0xfffu
#define WB_WAIT_CYCLES 3000000u
#define CHUNK 2048u
#define LARGE 65536u
#define N (LARGE/CHUNK)
typedef struct {uint32_t ctrl, buf, next, pad;} desc;
_Static_assert(sizeof(desc)==16,"AXI descriptor stride");
static _Alignas(64) volatile desc tx[N],rx[N];
static _Alignas(128) uint32_t sram[2][CHUNK/4];
static EXTERNAL _Alignas(128) uint32_t ext[2][LARGE/4];
static inline uint32_t cycles(void){uint32_t n;__asm__ volatile("csrr %0,mcycle":"=r"(n));return n;}
static bool wait_mask(uint32_t reg,uint32_t mask){
    uint32_t t=cycles();
    do{if((REG_READ(reg)&mask)==mask)return true;}while((uint32_t)(cycles()-t)<30000000u);
    return false;
}
/* SDK S31 writeback erratum: issue twice, as in esp_rom_cache_writeback_esp32p4_esp32s31.c.
 * Only core0, no concurrent cache operations. Do not use for unaligned ranges. */
bool myy_s31_cache_sync(void *ptr,uint32_t bytes,uint32_t op){
    uintptr_t a=(uintptr_t)ptr;
    uint32_t line=Cache_Get_L1_DCache_Line_Size();
    if(!line||(line&(line-1))||(a&(line-1))||(bytes&(line-1)))return false;
    FENCE();
    REG_WRITE(CACHE_SYNC_MAP_REG,CACHE_MAP_L1_DCACHE);
    REG_WRITE(CACHE_SYNC_ADDR_REG,(uint32_t)a);
    REG_WRITE(CACHE_SYNC_SIZE_REG,bytes);
    for(unsigned n=0;n<(op==CACHE_INVALIDATE_ENA?1u:2u);n++){
        REG_WRITE(CACHE_SYNC_CTRL_REG,op);
        if(!wait_mask(CACHE_SYNC_CTRL_REG,CACHE_SYNC_DONE))return false;
    }
    FENCE();return true;
}
static void dma_reset(void){
    REG_SET_BIT(HP_SYS_CLKRST_AXI_PDMA_CTRL0_REG,HP_SYS_CLKRST_REG_AXI_PDMA_SYS_CLK_EN);
    REG_SET_BIT(HP_SYS_CLKRST_AXI_PDMA_CTRL0_REG,HP_SYS_CLKRST_REG_AXI_PDMA_RST_EN);
    REG_CLR_BIT(HP_SYS_CLKRST_AXI_PDMA_CTRL0_REG,HP_SYS_CLKRST_REG_AXI_PDMA_RST_EN);
    FENCE();
}
static void dma_config(void){
    dma_reset();
    REG_SET_BIT(AXI_DMA_MISC_CONF_REG,AXI_DMA_CLK_EN);
    REG_SET_BIT(AXI_DMA_MISC_CONF_REG,AXI_DMA_AXIM_RST_RD_INTER|AXI_DMA_AXIM_RST_WR_INTER);
    REG_CLR_BIT(AXI_DMA_MISC_CONF_REG,AXI_DMA_AXIM_RST_RD_INTER|AXI_DMA_AXIM_RST_WR_INTER);
    REG_WRITE(AXI_DMA_INTR_MEM_START_ADDR_REG,0x2f000000);
    REG_WRITE(AXI_DMA_INTR_MEM_END_ADDR_REG,0x2f07ffff);
    REG_WRITE(AXI_DMA_EXTR_MEM_START_ADDR_REG,0x40000000);
    REG_WRITE(AXI_DMA_EXTR_MEM_END_ADDR_REG,0x53ffffff);
    REG_WRITE(AXI_DMA_IN_INT_ENA_CH0_REG,0);
    REG_WRITE(AXI_DMA_OUT_INT_ENA_CH0_REG,0);
    REG_WRITE(AXI_DMA_IN_INT_CLR_CH0_REG,0x7ff);
    REG_WRITE(AXI_DMA_OUT_INT_CLR_CH0_REG,0x7ff);
    /* 6 is first free M2M trigger in SDK AXI_DMA_LL_M2M_FREE_PERIPH_ID_MASK=0xffc0.
       Burst 64 bytes (log2(64)-3=3), external memory access enabled. */
    REG_WRITE(AXI_DMA_IN_PERI_SEL_CH0_REG,6);
    REG_WRITE(AXI_DMA_OUT_PERI_SEL_CH0_REG,6);
    REG_WRITE(AXI_DMA_IN_CONF0_CH0_REG,AXI_DMA_MEM_TRANS_EN_CH0|AXI_DMA_IN_ECC_AEC_EN_CH0|AXI_DMA_INDSCR_BURST_EN_CH0);
    REG_WRITE(AXI_DMA_OUT_CONF0_CH0_REG,AXI_DMA_OUT_AUTO_WRBACK_CH0|AXI_DMA_OUT_EOF_MODE_CH0|AXI_DMA_OUT_ECC_AEC_EN_CH0|AXI_DMA_OUTDSCR_BURST_EN_CH0);
    REG_SET_FIELD(AXI_DMA_IN_CONF0_CH0_REG,AXI_DMA_IN_BURST_SIZE_SEL_CH0,3);
    REG_SET_FIELD(AXI_DMA_OUT_CONF0_CH0_REG,AXI_DMA_OUT_BURST_SIZE_SEL_CH0,3);
    REG_SET_BIT(AXI_DMA_IN_CONF1_CH0_REG,AXI_DMA_IN_CHECK_OWNER_CH0);
    REG_SET_BIT(AXI_DMA_OUT_CONF1_CH0_REG,AXI_DMA_OUT_CHECK_OWNER_CH0);
    FENCE();
}
/* EOF/PARK are not a substitute for descriptor writeback visibility.
 * S31 HP SRAM is outside the external data cache. Volatile loads + I/O fence
 * sample the DMA-updated words; no CPU writes until DMA is reset. */
static unsigned desc_flags(unsigned i){
    uint32_t v=rx[i].ctrl,t=tx[i].ctrl;
    return ((v&OWNER)?1u:0u) |
           (((v>>12)&LEN_MASK)!=CHUNK?2u:0u) |
           ((v&ERR_EOF)?4u:0u) |
           ((t&OWNER)?8u:0u) |
           ((v&LEN_MASK)!=CHUNK?16u:0u) |
           ((t&LEN_MASK)!=CHUNK||((t>>12)&LEN_MASK)!=CHUNK?32u:0u);
}
static uint32_t word(unsigned i,uint32_t seed){return seed^(i*0x9e3779b9u);}
static bool copy_test(uint32_t *a,uint32_t *b,unsigned bytes,bool a_ext,bool b_ext,uint32_t seed,const char *name){
    unsigned n=bytes/CHUNK;
    if(!n||n>N||bytes%CHUNK)return false;
    for(unsigned i=0;i<bytes/4;i++){a[i]=word(i,seed);b[i]=~word(i,seed);}
    if(a_ext&&!myy_s31_cache_sync(a,bytes,CACHE_WRITEBACK_ENA))goto cache_fail;
    if(b_ext&&!myy_s31_cache_sync(b,bytes,CACHE_WRITEBACK_INVALIDATE_ENA))goto cache_fail;
    dma_config();
    for(unsigned i=0;i<n;i++){
        tx[i]=(desc){OWNER|(i+1==n?EOF_BIT:0)|(CHUNK<<12)|CHUNK,(uint32_t)(uintptr_t)(a+i*CHUNK/4),
            i+1<n?(uint32_t)(uintptr_t)&tx[i+1]:0,0};
        rx[i]=(desc){OWNER|CHUNK,(uint32_t)(uintptr_t)(b+i*CHUNK/4),
            i+1<n?(uint32_t)(uintptr_t)&rx[i+1]:0,0};
    }
    FENCE();
    REG_WRITE(AXI_DMA_IN_LINK2_CH0_REG,(uint32_t)(uintptr_t)rx);
    REG_WRITE(AXI_DMA_OUT_LINK2_CH0_REG,(uint32_t)(uintptr_t)tx);
    uint32_t t=cycles(),r=0,o=0;bool done=false;
    REG_SET_BIT(AXI_DMA_IN_LINK1_CH0_REG,AXI_DMA_INLINK_START_CH0);
    REG_SET_BIT(AXI_DMA_OUT_LINK1_CH0_REG,AXI_DMA_OUTLINK_START_CH0);
    do{
        r=REG_READ(AXI_DMA_IN_INT_RAW_CH0_REG);o=REG_READ(AXI_DMA_OUT_INT_RAW_CH0_REG);
        if((r&0x7fc)||(o&0x3f4))break;
        if((r&2u)&&(o&8u)&&(REG_READ(AXI_DMA_IN_LINK1_CH0_REG)&AXI_DMA_INLINK_PARK_CH0)&&
           (REG_READ(AXI_DMA_OUT_LINK1_CH0_REG)&AXI_DMA_OUTLINK_PARK_CH0)){done=true;break;}
    }while((uint32_t)(cycles()-t)<30000000u);
    uint32_t elapsed=cycles()-t;
    if(!done){
        esp_rom_printf("MYYK GDMA %s FAIL RX=%08x TX=%08x\n",name,r,o);
        esp_rom_printf("MYYK GDMA LINK RX=%08x TX=%08x\n",REG_READ(AXI_DMA_IN_LINK1_CH0_REG),REG_READ(AXI_DMA_OUT_LINK1_CH0_REG));
        dma_reset();return false;
    }
    FENCE();
    unsigned first=0,descerr=0;
    for(unsigned i=0;i<n;i++)if(desc_flags(i))first++;
    uint32_t wb=cycles();
    do{
        FENCE();
        descerr=0;
        for(unsigned i=0;i<n;i++)if(desc_flags(i))descerr++;
        r=REG_READ(AXI_DMA_IN_INT_RAW_CH0_REG);
        o=REG_READ(AXI_DMA_OUT_INT_RAW_CH0_REG);
        if((r&0x7fc)||(o&0x3f4))break;
        if(!descerr)break;
    }while((uint32_t)(cycles()-wb)<WB_WAIT_CYCLES);
    uint32_t wb_elapsed=cycles()-wb;
    bool hwerr=(r&0x7fc)||(o&0x3f4);
    esp_rom_printf("MYYK GDMA WB %s FIRST=%u FINAL=%u CYCLES=%u\n",name,first,descerr,wb_elapsed);
    esp_rom_printf("MYYK GDMA RAW RX=%08x TX=%08x\n",r,o);
    if(descerr||hwerr){
        unsigned shown=0;
        for(unsigned i=0;i<n&&shown<4;i++){
            unsigned f=desc_flags(i);
            if(f){
                esp_rom_printf("MYYK DESC i=%u FLAGS=%02x RX=%08x TX=%08x\n",i,f,rx[i].ctrl,tx[i].ctrl);
                shown++;
            }
        }
        esp_rom_printf("MYYK GDMA LINK RX=%08x TX=%08x\n",REG_READ(AXI_DMA_IN_LINK1_CH0_REG),REG_READ(AXI_DMA_OUT_LINK1_CH0_REG));
        /* Quiesce before touching destination on a failed writeback. */
        dma_reset();
        return false;
    }
    if(b_ext&&!myy_s31_cache_sync(b,bytes,CACHE_INVALIDATE_ENA))goto cache_fail;
    unsigned err=0;
    for(unsigned i=0;i<bytes/4;i++)if(b[i]!=word(i,seed)||a[i]!=word(i,seed))err++;
    esp_rom_printf("MYYK GDMA %s BYTES=%u CYCLES=%u ERR=%u DESCERR=%u\n",name,bytes,elapsed,err,descerr);
    dma_reset();
    return !err&&!descerr;
cache_fail:
    dma_reset();
    esp_rom_printf("MYYK GDMA %s CACHE FAIL\n",name);return false;
}
bool myy_s31_gdma_probe(void){
    esp_rom_printf("MYYK GDMA START line=%u\n",Cache_Get_L1_DCache_Line_Size());
    if(!copy_test(sram[0],sram[1],CHUNK,false,false,0xa5310031,"SRAM-SRAM"))return false;
    if(!copy_test(sram[0],ext[0],CHUNK,false,true,0x98765432,"SRAM-PSRAM"))return false;
    if(!copy_test(ext[0],sram[1],CHUNK,true,false,0x1234abcd,"PSRAM-SRAM"))return false;
    for(unsigned i=0;i<4;i++)if(!copy_test(ext[0],ext[1],LARGE,true,true,0x53100000+i,"PSRAM-PSRAM"))return false;
    esp_rom_printf("MYYK S31 GDMA CACHE PASS\n");return true;
}
