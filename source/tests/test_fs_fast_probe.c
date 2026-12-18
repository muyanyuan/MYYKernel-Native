/* Reuse sparse exFAT fixture builders, execute the actual boot FS probe with
 * independent simulated SD protocol transport (register engine tested separately). */
#define main fixture_main
#include "test_fs_ro.c"
#undef main
#include "sd_host.h"
#include <stdarg.h>
static unsigned width, multi_calls, fault, full_pass, fast_pass, full_fail, full_limit, fast_fail;
static uint64_t clock_ticks;
static char want_crc[32];
#define FILE_BYTES 10241u
uint64_t myy_fs_test_cycles(void){return clock_ticks+=32000;}
int esp_rom_printf(const char *fmt,...){
    char line[2048];va_list ap;va_start(ap,fmt);int n=vsnprintf(line,sizeof(line),fmt,ap);va_end(ap);
    if(strstr(line,"SD FAST QUAL RESULT=PASS"))fast_pass++;
    if(strstr(line,"SD FAST QUAL RESULT=FAIL"))fast_fail++;
    if(strstr(line,"FS FULL RESULT=PASS")){full_pass++;assert(strstr(line,"BYTES=10241 "));assert(strstr(line,want_crc));assert(strstr(line,"HEAD_MATCH=1 TAIL_MATCH=1"));}
    if(strstr(line,"FS FULL RESULT=FAIL"))full_fail++;
    if(strstr(line,"FS FULL RESULT=LIMIT"))full_limit++;
    return n;
}
static sd_result command(void *p,unsigned i,uint32_t arg,sd_resp type,uint32_t r[4],uint8_t *out){(void)p;(void)type;r[0]=0;switch(i){case 55:r[0]=32;break;case 6:assert(arg==2);break;case 13:r[0]=0x900;break;case 17:assert(out);if(!rd(0,arg,out))return SD_DATA;break;default:assert(0);}return SD_OK;}
bool sh_width(void *p,unsigned w){(void)p;width=w;return true;}
sd_result sh_multi(void *p,uint32_t arg,unsigned blocks,uint32_t r[4],uint8_t *out){(void)p;assert(width==4&&blocks>=2&&blocks<=4);multi_calls++;r[0]=0;
    if(fault==1)return SD_TIMEOUT;
    for(unsigned j=0;j<blocks;j++)assert(rd(0,arg+j,out+j*512));
    if(fault==2&&multi_calls==3)out[511]^=1; /* second payload differs on full file read */
    if(fault==3&&multi_calls==2)clock_ticks+=UINT64_C(10000000000);
    return SD_OK;}
extern bool myy_s31_fs_probe(sd_card *);
extern bool myy_fs_reference(fs_entry *,uint32_t *,uint64_t *);
int main(void){
    for(fault=0;fault<4;fault++){
        reset();ex_case(0);exset(at(601),name,9,8,FILE_BYTES,FILE_BYTES,3,false);
        uint32_t crc=~0u;for(unsigned j=0;j<(FILE_BYTES+511)/512;j++){uint8_t *b=at(606+j);for(unsigned k=0;k<512;k++)b[k]=(uint8_t)(j*19+k*3);unsigned n=FILE_BYTES-j*512<512?FILE_BYTES-j*512:512;crc=sd_crc32_update(crc,b,n);}
        snprintf(want_crc,sizeof(want_crc),"CRC32=%08x",~crc);
        width=1;multi_calls=full_pass=fast_pass=full_fail=full_limit=fast_fail=0;clock_ticks=0;
        sd_host mock={0};sd_card c={.bus={.ctx=&mock,.command=command},.sectors=capacity,.rca=0x12340000,.high_capacity=true,.ready=true};
        bool result=myy_s31_fs_probe(&c);
        fs_entry re;uint32_t rcrc;uint64_t rlba;
        assert(myy_fs_reference(&re,&rcrc,&rlba)==(fault==0));
        if(fault==0){assert(result&&fast_pass==1&&full_pass==1&&multi_calls>=3);assert(re.size==FILE_BYTES&&rcrc==~crc&&rlba==606);}
        if(fault==1)assert(!result&&fast_fail==1&&!full_pass);
        if(fault==2)assert(!result&&fast_pass==1&&full_fail==1&&!c.ready);
        if(fault==3)assert(result&&fast_pass==1&&full_limit==1&&c.ready);
    }
    puts("PASS actual boot FS fast probe: CMD17/CMD18 cross-check, full CRC, double-read mismatch, failed fast command, elapsed budget");
}
