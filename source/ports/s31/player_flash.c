#include "player_flash.h"
#include "player_flash_qual.h"
#include "flac_md5.h"
#if MYY_PERSIST_FLASH
#include <stdatomic.h>
#include "esp_attr.h"
#include "esp_flash.h"
#include "esp_private/esp_flash_internal.h"
#include "esp_efuse.h"
#include "esp_cpu.h"
#include "esp_memory_utils.h"
#include "soc/soc_caps.h"
#include "idle_runtime.h"
#include "watchdog_probe.h"
#define DATA_BASE 0x310000u
#define DATA_SIZE 0x100000u
#define TABLE_BASE 0x8000u
#define TABLE_BYTES 0xc00u
_Static_assert(PFQ_REGION==DATA_SIZE,"journal and qualification size");
/* Private SDK no-OS driver. Do not call while a native task, ISR, display DMA,
 * audio DMA or PSRAM access on the other hart can run. */
static DRAM_ATTR _Atomic unsigned pf_request,pf_parked,pf_online;
static DRAM_ATTR uint32_t pf_bounce[64];
static DRAM_ATTR uint8_t pf_table[TABLE_BYTES];
static bool enabled,failed,qualified;
extern int esp_rom_printf(const char *,...);
extern unsigned myy_s31_stream_state(void);
extern bool myy_s31_wav_active(void),myy_s31_source_seeking(void);
static inline __attribute__((always_inline)) unsigned irq_off(void){unsigned old;__asm__ volatile("csrrc %0,mstatus,%1":"=r"(old):"r"(8u):"memory");return old;}
static inline __attribute__((always_inline)) void irq_restore(unsigned old){if(old&8u)__asm__ volatile("csrsi mstatus,8":::"memory");}
static inline __attribute__((always_inline)) uint32_t cyc(void){uint32_t x;__asm__ volatile("rdcycle %0":"=r"(x));return x;}
void myy_player_flash_render_online(void){atomic_store_explicit(&pf_online,1,memory_order_release);}
void IRAM_ATTR myy_player_flash_render_checkpoint(void){
    if(!atomic_load_explicit(&pf_request,memory_order_acquire))return;
    unsigned old=irq_off();
    /* Refuse to acknowledge if caller stack is not internal DRAM. */
    if(!esp_ptr_in_dram((const void *)&old)){irq_restore(old);return;}
#if SOC_BRANCH_PREDICTOR_SUPPORTED
    esp_cpu_branch_prediction_disable();
#endif
    atomic_store_explicit(&pf_parked,1,memory_order_release);
    while(atomic_load_explicit(&pf_request,memory_order_acquire)){__asm__ volatile("nop");}
#if SOC_BRANCH_PREDICTOR_SUPPORTED
    esp_cpu_branch_prediction_enable();
#endif
    atomic_store_explicit(&pf_parked,0,memory_order_release);irq_restore(old);
}
static bool park(void){
    unsigned stack_marker=0;
    if(!enabled||failed||!esp_ptr_in_dram(&stack_marker)||!atomic_load_explicit(&pf_online,memory_order_acquire)||myy_s31_stream_state()==1u||myy_s31_wav_active()||myy_s31_source_seeking())return false;
    if(atomic_load_explicit(&pf_parked,memory_order_acquire))return false;
    atomic_store_explicit(&pf_request,1,memory_order_release);myy_s31_idle_kick_render();uint32_t t=cyc();
    while(!atomic_load_explicit(&pf_parked,memory_order_acquire)){
        if(cyc()-t>160000000u){
            atomic_store_explicit(&pf_request,0,memory_order_release);
            failed=true;
            return false;
        }
    }
    return true;
}
static bool unpark(bool ok){
    atomic_store_explicit(&pf_request,0,memory_order_release);uint32_t t=cyc();
    while(atomic_load_explicit(&pf_parked,memory_order_acquire)){
        if(cyc()-t>160000000u){
            failed=true;
            return false;
        }
    }
    if(!ok)failed=true;
    myy_rwdt_feed();return ok;
}
/* Exact expected board layout: refuse every other partition arrangement. */
static bool table_check(const uint8_t *p){
    static const struct {const char *name;uint32_t addr,size;uint8_t type,sub;} expected[]={
        {"nvs",0x9000u,0x6000u,1,2},{"phy_init",0xf000u,0x1000u,1,1},
        {"factory",0x10000u,0x300000u,0,0},{"myy_store",DATA_BASE,DATA_SIZE,1,0x40},
        {"cdrom",0x410000u,0x1f0000u,1,66},{"font",0x600000u,0x600000u,1,65},
        {"ota_0",0xc00000u,0x400000u,0,0x10}
    };
    unsigned seen=0;bool end=false;
    for(unsigned i=0;i<TABLE_BYTES;i+=32){
        const uint8_t *e=p+i;unsigned magic=(unsigned)e[0]|((unsigned)e[1]<<8);
        if(magic==0xebebu){
            /* Require the standard generated table MD5, followed by erased tail. */
            for(unsigned k=2;k<16;k++)if(e[k]!=0xffu)return false;
            flac_md5 md;uint8_t digest[16];flac_md5_init(&md);flac_md5_update(&md,p,i);flac_md5_final(&md,digest);
            for(unsigned k=0;k<16;k++)if(e[16+k]!=digest[k])return false;
            for(unsigned k=i+32u;k<TABLE_BYTES;k++)if(p[k]!=0xffu)return false;
            end=true;break;
        }
        if(magic!=0x50aau||pj_get(e+28))return false;
        bool match=false;
        for(unsigned j=0;j<sizeof expected/sizeof expected[0];j++){
            if(pj_get(e+4)!=expected[j].addr||pj_get(e+8)!=expected[j].size||e[2]!=expected[j].type||e[3]!=expected[j].sub)continue;
            unsigned k=0;while(k<16&&expected[j].name[k]&&e[12+k]==(uint8_t)expected[j].name[k])k++;
            if(k==16||expected[j].name[k]||e[12+k]||(seen&(1u<<j)))return false;
            seen|=1u<<j;match=true;break;
        }
        if(!match)return false;
    }
    return end&&seen==((1u<<(sizeof expected/sizeof expected[0]))-1u);
}
void myy_player_flash_init_early(void){
    /* Core1 not released yet; SDK application/RTOS init is intentionally absent. */
    if(esp_efuse_is_flash_encryption_enabled()){esp_rom_printf("MYYK PERSIST DISABLED ENCRYPTED_FLASH\n");return;}
    unsigned stack_marker=0;
    if(!esp_ptr_in_dram(&stack_marker)||!esp_ptr_in_dram(pf_bounce)||!esp_ptr_in_dram(pf_table)){esp_rom_printf("MYYK PERSIST DISABLED DRAM\n");return;}
    unsigned old=irq_off();
    bool init= (esp_flash_default_chip||esp_flash_init_default_chip()==ESP_OK)&&esp_flash_default_chip&&esp_flash_app_disable_os_functions(esp_flash_default_chip)==ESP_OK;
    uint32_t size=0;
    bool layout=init&&esp_flash_get_size(esp_flash_default_chip,&size)==ESP_OK&&size==0x1000000u&&esp_flash_read(esp_flash_default_chip,pf_table,TABLE_BASE,TABLE_BYTES)==ESP_OK;
    irq_restore(old);
    if(!init){esp_rom_printf("MYYK PERSIST DISABLED FLASH_INIT\n");return;}
    if(!layout||!table_check(pf_table)){
        esp_rom_printf("MYYK PERSIST DISABLED NO_DEDICATED_PARTITION\n");return;
    }
    enabled=true;esp_rom_printf("MYYK PERSIST PARTITION=PASS BASE=%08x SIZE=%u JOURNAL=%u\n",DATA_BASE,DATA_SIZE,PJ_BYTES);
}
static bool bounds(unsigned off,unsigned n){return off<=DATA_SIZE&&n<=DATA_SIZE-off;}
static bool raw_read(void *ctx, unsigned off, void *dst, unsigned n){
    (void)ctx;
    uint8_t *p=dst;
    if(!bounds(off,n)||!p){
        return false;
    }
    while(n){
        unsigned base=off&~3u, skip=off-base, k=n;
        if(k>sizeof pf_bounce-skip){
            k=sizeof pf_bounce-skip;
        }
        unsigned len=(skip+k+3u)&~3u;
        if(!park()){
            return false;
        }
        unsigned old=irq_off();
        bool ok=esp_flash_read(esp_flash_default_chip,pf_bounce,DATA_BASE+base,len)==ESP_OK;
        irq_restore(old);
        if(!unpark(ok)){
            return false;
        }
        for(unsigned i=0;i<k;i++){
            p[i]=((const uint8_t*)pf_bounce)[skip+i];
        }
        p+=k;
        off+=k;
        n-=k;
    }
    return true;
}
static bool raw_erase(void *ctx, unsigned off, unsigned n){
    (void)ctx;
    if(!bounds(off,n)||(off&4095u)||(n&4095u)){
        return false;
    }
    for(;n;n-=4096u,off+=4096u){
        if(!park()){
            return false;
        }
        unsigned old=irq_off();
        bool ok=esp_flash_erase_region(esp_flash_default_chip,DATA_BASE+off,4096u)==ESP_OK;
        irq_restore(old);
        if(!unpark(ok)){
            return false;
        }
    }
    return true;
}
static bool raw_write(void *ctx, unsigned off, const void *src, unsigned n){
    (void)ctx;
    const uint8_t *p=src;
    if(!bounds(off,n)||(off&3u)||(n&3u)||!p){
        return false;
    }
    while(n){
        unsigned k=n>sizeof pf_bounce?sizeof pf_bounce:n;
        for(unsigned i=0;i<k;i++){
            ((uint8_t*)pf_bounce)[i]=p[i];
        }
        if(!park()){
            return false;
        }
        unsigned old=irq_off();
        bool ok=esp_flash_write(esp_flash_default_chip,pf_bounce,DATA_BASE+off,k)==ESP_OK;
        irq_restore(old);
        if(!unpark(ok)){
            return false;
        }
        p+=k;
        off+=k;
        n-=k;
    }
    return true;
}
/* Journal callbacks cannot access the reserved qualification sectors. */
static bool journal_bounds(unsigned off,unsigned n){return off<=PJ_BYTES&&n<=PJ_BYTES-off;}
static bool read_io(void *c,unsigned off,void *p,unsigned n){return qualified&&journal_bounds(off,n)&&raw_read(c,off,p,n);}
static bool erase_io(void *c,unsigned off,unsigned n){return qualified&&journal_bounds(off,n)&&raw_erase(c,off,n);}
static bool write_io(void *c,unsigned off,const void *p,unsigned n){return qualified&&journal_bounds(off,n)&&raw_write(c,off,p,n);}
const pj_io *myy_player_flash_io(void){
    static const pj_io raw={0,DATA_SIZE,raw_read,raw_erase,raw_write};
    static const pj_io io={0,PJ_BYTES,read_io,erase_io,write_io};
    if(!enabled||failed)return 0;
    if(!qualified){
        if(!atomic_load_explicit(&pf_online,memory_order_acquire))return 0;
        unsigned r=pfq_run(&raw);
        if(!r){failed=true;esp_rom_printf("MYYK PERSIST QUAL RESULT=FAIL FALLBACK=READ_ONLY_SCAN\n");return 0;}
        qualified=true;esp_rom_printf("MYYK PERSIST QUAL RESULT=PASS MODE=%s DUAL_HART=1\n",r==1?"PROGRAM_ERASE":"SAVED_MARKER_READ");
    }
    return &io;
}
#endif
