/* S31 V1 board: dedicated SD pads GPIO20..25, slot 0. No SDK host driver,
 * RTOS, media writes, voltage switching, or IRQ registration. Exclusive boot Core0. */
#include <stdint.h>
#include <stdbool.h>
#include "soc/soc.h"
#include "soc/sdmmc_reg.h"
#include "soc/hp_sys_clkrst_struct.h"
#include "soc/cnnt_sys_struct.h"
#include "soc/cnnt_io_mux_struct.h"
#include "soc/pmu_struct.h"
#include "watchdog_probe.h"
#include "sd_host.h"
#include "sd_resident.h"
#include "storage_overlap.h"
#ifndef MYY_SD_AUDIO_OVERLAP
#define MYY_SD_AUDIO_OVERLAP 0
#endif
#ifndef MYY_SD_RESIDENT
#define MYY_SD_RESIDENT 1
#endif
extern void esp_rom_delay_us(uint32_t);
extern int esp_rom_printf(const char *,...);
_Static_assert(SDHOST_RESP0_REG==DR_REG_SDHOST_BASE+SH_RESP0,"SDHOST response layout");
_Static_assert(SDHOST_BUFFIFO_REG==DR_REG_SDHOST_BASE+SH_FIFO,"SDHOST FIFO layout");
_Static_assert(SDHOST_SEND_AUTO_STOP==(1u<<12),"SDHOST automatic stop bit");
_Static_assert(SDHOST_IDINTEN_REG==DR_REG_SDHOST_BASE+SH_IDINTEN,"SDHOST DMA mask layout");
#if MYY_SD_RESIDENT
static _Alignas(64) volatile sd_idmac_desc descriptor[8];
static _Alignas(64) volatile uint8_t bounce[16384];
#else
static _Alignas(64) volatile sd_idmac_desc descriptor[1];
static _Alignas(64) volatile uint8_t bounce[2048];
#endif
static sd_host h;static sd_card c;
#if MYY_SD_RESIDENT
static bool resident_eligible,resident_attempted;
#if MYY_SD_AUDIO_OVERLAP
static bool (*storage_wait_hook)(void);
static unsigned storage_dma_wait_audio;
#endif
#endif
static uint8_t sample[512],again[512];
static uint32_t readreg(void *p,unsigned r){(void)p;if(r==SH_FIFO)return *(volatile const uint32_t *)(uintptr_t)SDHOST_BUFFIFO_REG;return REG_READ(DR_REG_SDHOST_BASE+r);}
static void writereg(void *p,unsigned r,uint32_t v){(void)p;REG_WRITE(DR_REG_SDHOST_BASE+r,v);}
static void barrier(void *p){(void)p;__asm__ volatile("fence iorw,iorw":::"memory");}
static void wait_us(void *p,unsigned us){(void)p;while(us){unsigned n=us>10000?10000:us;esp_rom_delay_us(n);us-=n;
#if MYY_SD_RESIDENT && MYY_SD_AUDIO_OVERLAP
    if(storage_wait_hook){
        bool data_wait=h.phase==5&&((h.cmdword&63u)==17u||(h.cmdword&63u)==18u)&&!(readreg(0,SH_RINTSTS)&(1u<<3));
        if(storage_wait_hook()&&data_wait)storage_dma_wait_audio++;
    }
#endif
    } /* feed only every ~10ms for poll */
    static unsigned calls;if(++calls>=1000){calls=0;myy_rwdt_feed();}}
static void card_delay(void *p,unsigned us){(void)p;esp_rom_delay_us(us);myy_rwdt_feed();}
static void enable(void){
    /* S31 clock/pad sequence follows the installed c43d665a low-level definitions.
     * This changes only SD-domain fields; no external AXP2101 rail changes. */
    HP_SYS_CLKRST.sdio_host_ctrl0.reg_sdmmc_sys_clk_en=1;
    CNNT_SYS_REG.sys_hp_sdmmc_ctrl.sys_sdmmc_rst_en=1;
    CNNT_SYS_REG.sys_hp_sdmmc_ctrl.sys_sdmmc_rst_en=0;
    CNNT_SYS_REG.sys_sdmmc_mem_lp_ctrl.sys_sdmmc_mem_lp_force_ctrl=1;
    CNNT_SYS_REG.sys_sdmmc_mem_lp_ctrl.sys_sdmmc_mem_lp_en=0;
    PMU.vdd_sdio_cfg.sdio_sw_power_sel=0;
    CNNT_PAD_CTRL.ctrl.sdio_pad_pin_ctrl_ded_sel=1;
    HP_SYS_CLKRST.sdio_host_ctrl0.reg_sdio_hs_mode=0;
    HP_SYS_CLKRST.sdio_host_ctrl0.reg_sdio_ls_clk_src_sel=0;
    HP_SYS_CLKRST.sdio_host_ctrl0.reg_sdio_ls_clk_en=1;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_clk_edge_h=3;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_clk_edge_n=7;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_clk_edge_l=7;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_drv_clk_en=1;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_sam_clk_en=1;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_slf_clk_en=1;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_drv_clk_edge_sel=1;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_sam_clk_edge_sel=0;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_slf_clk_edge_sel=0;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_clk_edge_cfg_update=1;
    HP_SYS_CLKRST.sdio_host_func_ctrl0.reg_sdio_ls_clk_edge_cfg_update=0;
    barrier(0);esp_rom_delay_us(20000);
}
static void disable(void){
    /* Force controller reset even if the command engine failed to stop. Never reuse
     * its static DMA memory for another peripheral. No card power cycling. */
    CNNT_SYS_REG.sys_hp_sdmmc_ctrl.sys_sdmmc_rst_en=1;
    barrier(0);HP_SYS_CLKRST.sdio_host_ctrl0.reg_sdio_ls_clk_en=0;
    HP_SYS_CLKRST.sdio_host_ctrl0.reg_sdmmc_sys_clk_en=0;barrier(0);
}
#ifndef MYY_FS_PROBE
#define MYY_FS_PROBE 1
#endif
#ifndef MYY_SD_PIO_PROBE
#define MYY_SD_PIO_PROBE 0
#endif
#ifndef MYY_SD_IDMAC_PROBE
#define MYY_SD_IDMAC_PROBE 1
#endif
typedef struct {bool pass;unsigned reads;uint32_t crc[3];uint64_t sectors;} sd_run;
static sd_run run_probe(bool pio,const sd_run *other){
    const char *mode=pio?"PIO":"IDMAC";
    h=(sd_host){.rd=readreg,.wr=writereg,.delay=wait_us,.fence=barrier,.desc=descriptor,.bounce=bounce,.desc_bus=(uint32_t)(uintptr_t)descriptor,.bounce_bus=(uint32_t)(uintptr_t)bounce,.pio=pio,.bounce_capacity=sizeof(bounce),.desc_capacity=sizeof(descriptor)/sizeof(descriptor[0])};
    c=(sd_card){0};sd_result e=SD_HOST;sd_run res={0};bool stopped=false;
    esp_rom_printf("MYYK SD CONFIG SLOT=0 PINS=20,21,22,23,24,25 WIDTH=1 HOST_DIV=8 INIT_DIV=128 READ_DIV=4 MODE=READ_ONLY BACKEND=%s\n",mode);
    enable();
    esp_rom_printf("MYYK SD HOST VER=%08x HCON=%08x DESC=%08x BUF=%08x BACKEND=%s\n",readreg(0,SH_VERID),readreg(0,SH_HCON),h.desc_bus,h.bounce_bus,mode);
    if(sh_reset(&h)){
        e=sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay});
        if(!e){
            res.sectors=c.sectors;
            esp_rom_printf("MYYK SD CARD OCR=%08x RCA=%04x HC=%u SECTORS_HI=%u SECTORS_LO=%u CSD=%08x/%08x/%08x/%08x BACKEND=%s\n",c.ocr,c.rca>>16,(unsigned)c.high_capacity,(unsigned)(c.sectors>>32),(unsigned)c.sectors,c.csd[3],c.csd[2],c.csd[1],c.csd[0],mode);
            uint64_t lbas[3]={0,c.sectors/2,c.sectors-1};
            if(other&&other->pass&&other->sectors!=c.sectors)e=SD_MISMATCH;
            for(unsigned i=0;i<3&&!e;i++){
                unsigned pair_reads=0;
                e=sd_read_pair(&c,lbas[i],sample,again,&pair_reads);res.reads+=pair_reads;
                if(e&&pair_reads!=2)break;
                res.crc[i]=sd_crc32(sample,512);
                if(other&&other->pass&&res.crc[i]!=other->crc[i])e=SD_MISMATCH;
                esp_rom_printf("MYYK SD READ BACKEND=%s LBA=%u CRC32=%08x REPEAT=%08x MATCH=%u HINT=%s\n",mode,(unsigned)lbas[i],res.crc[i],sd_crc32(again,512),(unsigned)(e==SD_OK),i==0?sd_boot_hint(sample):"NONE");
                myy_rwdt_feed();
            }
        }
    }
    /* Preserve block qualification diagnostics separately from filesystem I/O. */
    sd_host qualified=h;unsigned qualified_cmd=c.last_cmd;
    /* Keep the qualified controller live for bounded filesystem verification. */
#if MYY_FS_PROBE && !MYY_NORMAL_PLAYER
    if(!pio&&!e&&res.reads==6){
        extern bool myy_s31_fs_probe(sd_card *);
        if(!myy_s31_fs_probe(&c)){
            /* Never retry fast I/O on an uncertain card state. Reset host, CMD0,
             * reidentify, then compare LBA0 against the original qualification. */
            sh_stop(&h);disable();enable();unsigned n=0;
            sd_result fallback=SD_HOST;
            if(sh_reset(&h))fallback=sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay});
            if(!fallback)fallback=sd_read_pair(&c,0,sample,again,&n);
            if(!fallback&&(c.sectors!=res.sectors||sd_crc32(sample,512)!=res.crc[0]))fallback=SD_MISMATCH;
            esp_rom_printf("MYYK SD FAST FALLBACK RESULT=%s ERR=%u WIDTH=1 BLOCKS=1 READS=%u WRITE=0\n",fallback?"FAIL":"PASS",(unsigned)fallback,n);
            if(fallback)e=fallback;
        }
    }
#endif
    /* Preserve snapshots before shutdown; captured by command engine before FIFO/IDMAC reset. */
    unsigned phase=qualified.phase;uint32_t raw=qualified.raw,idsts=qualified.idsts,status=qualified.status,word=qualified.cmdword;
    stopped=sh_stop(&h);disable();myy_rwdt_feed();
    res.pass=!e&&stopped&&res.reads==6;
    h=qualified; /* log the original six-read qualification only */
#if MYY_SD_RESIDENT
    if(!pio)resident_eligible=res.pass;
#endif
    esp_rom_printf("MYYK SD BACKEND=%s RESULT=%s ERR=%u CMD=%u PHASE=%u RAW=%08x IDSTS=%08x STATUS=%08x CMDWORD=%08x READS=%u STOP=%u WRITE=0\n",mode,res.pass?"PASS":"FAIL",(unsigned)(e?e:stopped?0:SD_HOST),qualified_cmd,phase,raw,idsts,status,word,res.reads,(unsigned)stopped);
    esp_rom_printf("MYYK SD DATA DIAG BACKEND=%s CTRL=%08x BMOD=%08x DBADDR=%08x DSCADDR=%08x BUFADDR=%08x DES0=%08x TCBCNT=%u TBBCNT=%u FIFO_COUNT=%u PIO_WORDS=%u FIFOTH=%08x\n",mode,h.ctrl,h.bmod,h.dbaddr,h.dscaddr,h.bufaddr,h.desc_flags,h.card_bytes,h.host_bytes,(unsigned)((status>>17)&0x1fff),h.pio_words,h.fifoth);
    esp_rom_printf("MYYK SD COMPLETION BACKEND=%s MODE=%s IDINTEN=%08x INTMASK=%08x DES1=%08x DES2=%08x DES3=%08x PIO_BEFORE=%u PIO_AFTER=%u PREFILL=%02x RI_READS=%u POLL_READS=%u PIO_CONFIRMED=%u\n",mode,h.completion==1?"RI":h.completion==2?"IDLE_POLL":h.completion==3?"FIFO":"NONE",h.idinten,h.intmask,h.desc_size,h.desc_buf,h.desc_next,h.pio_before,h.pio_after,h.poison,h.ri_reads,h.poll_reads,h.pio_reads);
    return res;
}
void myy_s31_sd_probe(void){
    sd_run p={0},d={0};
#if MYY_SD_PIO_PROBE
    p=run_probe(true,0);
#endif
#if MYY_SD_IDMAC_PROBE
    /* Reset and reinitialize independently, even when PIO failed. */
    d=run_probe(false,&p);
#endif
    esp_rom_printf("MYYK SD PROBE RESULT=%s PIO=%s IDMAC=%s CROSS_CRC=%s PIO_READS=%u DMA_READS=%u WRITE=0 SCOPE=BOOT_ONLY QUAL=%s\n",d.pass&&(!MYY_SD_PIO_PROBE||p.pass)?"PASS":p.pass||d.pass?"PARTIAL":"FAIL",MYY_SD_PIO_PROBE?(p.pass?"PASS":"FAIL"):"SKIP",MYY_SD_IDMAC_PROBE?(d.pass?"PASS":"FAIL"):"SKIP",p.pass&&d.pass?"PASS":"UNVERIFIED",p.reads,d.reads,MYY_SD_PIO_PROBE?"DUAL_BACKEND":"IDMAC_ONLY");
}

#if MYY_SD_RESIDENT
static bool resident_reset(sd_card *card){
    disable();enable();
    return sh_reset(&h)&&sd_init(card,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK;
}
#if MYY_NORMAL_PLAYER
bool myy_s31_storage_normal(void){
    if(!resident_eligible||resident_attempted)return false;
    resident_attempted=true;
    if(myy_sd_resident_mount_normal(&c,resident_reset,disable))return true;
    disable();esp_rom_printf("MYYK STORAGE NORMAL RESULT=FAIL WRITE=0\n");return false;
}
#endif
bool myy_s31_storage_prepare(void){
    if(!resident_eligible)return false;
    if(!resident_attempted){resident_attempted=true;
        if(!myy_sd_resident_attach(&c,resident_reset,disable)){
            disable();esp_rom_printf("MYYK STORAGE RESIDENT DISABLED REASON=QUALIFICATION_OR_REFERENCE\n");return false;
        }
    }
    return myy_sd_resident_pending();
}
bool myy_s31_storage_poll(void){
    if(!myy_s31_storage_prepare())return false;
    myy_sd_resident_step();return myy_sd_resident_pending();
}
#if MYY_SD_AUDIO_OVERLAP
/* Hook is installed only during one foreground file step. Never enters SD
 * again, never runs in IRQ, and is cleared before returning to the root. */
bool myy_s31_storage_overlap_step(bool (*checkpoint)(void)){
    if(!checkpoint||!myy_sd_resident_pending())return false;
    storage_wait_hook=checkpoint;
    (void)checkpoint();myy_sd_resident_step_mode(true,checkpoint);(void)checkpoint();
    storage_wait_hook=0;
    return myy_sd_resident_pending();
}
unsigned myy_s31_storage_dma_wait_audio(void){return storage_dma_wait_audio;}
void myy_s31_storage_report(void){myy_sd_resident_report();}
bool myy_s31_storage_verified(void){return myy_sd_resident_service()!=0;}
void myy_s31_storage_abort(void){storage_wait_hook=0;myy_sd_resident_abort();}
#endif
#endif
