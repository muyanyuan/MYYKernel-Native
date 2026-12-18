#include "sd_native.h"
#define R1_ERRORS 0xfdffe008u
static uint32_t bits(const uint32_t *r,unsigned l,unsigned n){
    uint64_t v=r[l/32]; if(l/32<3) v|=(uint64_t)r[l/32+1]<<32;
    return (uint32_t)((v>>(l%32))&((UINT64_C(1)<<n)-1));
}
sd_result sd_decode_csd(const uint32_t r[4],uint64_t *sectors){
    if(!r||!sectors)return SD_CAPACITY;
    uint64_t count=0; unsigned type=bits(r,126,2);
    if(type==1)count=((uint64_t)bits(r,48,22)+1)*1024;
    else if(type==0){unsigned len=bits(r,80,4),mult=bits(r,47,3); if(len<9||len>11)return SD_CAPACITY;count=((uint64_t)bits(r,62,12)+1)<<(mult+2+len-9);}
    else return SD_CAPACITY;
    if(!count||count>(UINT64_C(1)<<32))return SD_CAPACITY;
    *sectors=count;return SD_OK;
}
static sd_result cmd(sd_card *c,unsigned i,uint32_t arg,sd_resp t,uint32_t r[4],uint8_t *data){
    c->last_cmd=i; for(unsigned j=0;j<4;j++)r[j]=0;
    sd_result e=c->bus.command(c->bus.ctx,i,arg,t,r,data);
    if(e)return e;
    if((t==SD_R1&&(r[0]&R1_ERRORS))||(t==SD_R6&&(r[0]&0xe000u)))return SD_RESPONSE;
    return SD_OK;
}
#define TRY(x) do{sd_result e=(x);if(e)return e;}while(0)
sd_result sd_init(sd_card *c,sd_bus bus){
    if(!c||!bus.command||!bus.clock||!bus.delay)return SD_HOST;
    *c=(sd_card){.bus=bus};uint32_t r[4];
    if(!bus.clock(bus.ctx,128))return SD_HOST;
    TRY(cmd(c,0,0,SD_R0,r,0));bus.delay(bus.ctx,2000);
    sd_result e=cmd(c,8,0x1aa,SD_R7,r,0);bool v2=e==SD_OK;
    if(e!=SD_OK&&e!=SD_TIMEOUT)return e;
    if(v2&&(r[0]&0xfffu)!=0x1aau)return SD_RESPONSE;
    for(unsigned i=0;i<120;i++){
        TRY(cmd(c,55,0,SD_R1,r,0)); if(!(r[0]&32))return SD_RESPONSE;
        TRY(cmd(c,41,0x00ff8000u|(v2?0x40000000u:0),SD_R3,r,0));
        c->ocr=r[0];if(c->ocr&0x80000000u)break;bus.delay(bus.ctx,10000);
    }
    if(!(c->ocr&0x80000000u))return SD_TIMEOUT;
    if(!(c->ocr&0x00ff8000u))return SD_RESPONSE;
    c->high_capacity=(c->ocr&0x40000000u)!=0;
    if(c->high_capacity&&!v2)return SD_RESPONSE;
    TRY(cmd(c,2,0,SD_R2,c->cid,0));
    TRY(cmd(c,3,0,SD_R6,r,0));c->rca=r[0]&0xffff0000u;if(!c->rca)return SD_RESPONSE;
    TRY(cmd(c,9,c->rca,SD_R2,c->csd,0));TRY(sd_decode_csd(c->csd,&c->sectors));
    if((bits(c->csd,126,2)==1)!=c->high_capacity)return SD_CAPACITY;
    TRY(cmd(c,7,c->rca,SD_R1,r,0));
    for(unsigned i=0;i<100;i++){
        TRY(cmd(c,13,c->rca,SD_R1,r,0));if((r[0]&0x1f00u)==0x900u)break;
        if(i==99)return SD_TIMEOUT;
        bus.delay(bus.ctx,1000);
    }
    if(!c->high_capacity)TRY(cmd(c,16,512,SD_R1,r,0));
    if(!bus.clock(bus.ctx,4))return SD_HOST;
    c->ready=true;return SD_OK;
}
sd_result sd_read(sd_card *c,uint64_t lba,uint8_t out[512]){
    if(!c||!c->ready||!out||lba>=c->sectors||lba>UINT32_MAX||(!c->high_capacity&&lba>UINT32_MAX/512u))return SD_RANGE;
    uint32_t r[4];sd_result e=cmd(c,17,(uint32_t)(c->high_capacity?lba:lba*512),SD_R1,r,out);
    if(e)c->ready=false;
    return e;
}
sd_result sd_read_pair(sd_card *c,uint64_t lba,uint8_t a[512],uint8_t b[512],unsigned *reads){
    if(!a||!b||a==b||!reads)return SD_RANGE;
    *reads=0;sd_result e=sd_read(c,lba,a);if(e)return e;
    (*reads)++;e=sd_read(c,lba,b);if(e)return e;(*reads)++;
    for(unsigned j=0;j<512;j++)if(a[j]!=b[j]){c->ready=false;return SD_MISMATCH;}
    return SD_OK;
}
uint32_t sd_crc32_update(uint32_t x,const uint8_t *p,unsigned n){while(n--){x^=*p++;for(unsigned j=0;j<8;j++)x=(x>>1)^(0xedb88320u&-(x&1u));}return x;}
uint32_t sd_crc32(const uint8_t *p,unsigned n){return ~sd_crc32_update(~0u,p,n);}
static bool match(const uint8_t *p,const char *s,unsigned n){while(n--)if(*p++!=(uint8_t)*s++)return false;return true;}
const char *sd_boot_hint(const uint8_t d[512]){
    if(d[510]!=0x55||d[511]!=0xaa)return "NO_SIGNATURE";
    if(match(d+3,"EXFAT   ",8))return "EXFAT_OEM";
    if(match(d+82,"FAT32   ",8))return "FAT32_LABEL";
    return "BOOT_OR_MBR";
}

sd_result sd_width4(sd_card *c,bool (*width)(void *,unsigned)){
    if(!c||!c->ready||!width)return SD_RANGE;
    uint32_t r[4];sd_result e=cmd(c,55,c->rca,SD_R1,r,0);
    if(!e&&!(r[0]&32))e=SD_RESPONSE;
    if(!e)e=cmd(c,6,2,SD_R1,r,0);
    if(!e&&!width(c->bus.ctx,4))e=SD_HOST;
    if(!e)e=cmd(c,13,c->rca,SD_R1,r,0);
    if(!e&&(r[0]&0x1f00u)!=0x900u)e=SD_RESPONSE;
    if(e)c->ready=false;
    return e;
}
sd_result sd_read_multi(sd_card *c,sd_multi_fn fn,uint64_t lba,unsigned n,uint8_t *out){
    if(!c||!c->ready||!fn||!out||n<2||n>SD_MAX_BLOCKS||lba>=c->sectors||n>c->sectors-lba||lba+n-1>UINT32_MAX||(!c->high_capacity&&lba+n-1>UINT32_MAX/512u))return SD_RANGE;
    uint32_t r[4]={0};c->last_cmd=18;
    sd_result e=fn(c->bus.ctx,(uint32_t)(c->high_capacity?lba:lba*512),n,r,out);
    if(!e&&(r[0]&R1_ERRORS))e=SD_RESPONSE;
    if(!e)e=cmd(c,13,c->rca,SD_R1,r,0);
    if(!e&&(r[0]&0x1f00u)!=0x900u)e=SD_RESPONSE;
    if(e)c->ready=false;
    return e;
}
