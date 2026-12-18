/* Boot-only bounded filesystem verification, after verified IDMAC reads. */
#include "fs_ro.h"
#include "sd_native.h"
#include "sd_host.h"
#ifdef MYY_FS_HOST_TEST
extern uint64_t myy_fs_test_cycles(void);
static void myy_rwdt_feed(void){}
#else
#include "watchdog_probe.h"
#endif
extern int esp_rom_printf(const char *,...);
#define DEPTH 4u
#define READ_LIMIT 768u
static fs_volume v;
static fs_dir dirs[DEPTH];
static fs_entry entry;
static bool reference_ok;static uint32_t reference_crc;
static uint64_t reference_lba;
bool myy_fs_reference(fs_entry *e,uint32_t *crc,uint64_t *lba){if(!reference_ok)return false;*e=entry;*crc=reference_crc;*lba=reference_lba;return true;}
static uint8_t verify[512], head[1024], tail[512];
typedef struct {sd_card *card;unsigned reads;uint32_t started;bool budget;} probe_io;
static uint32_t cycles(void){
#ifdef MYY_FS_HOST_TEST
    return (uint32_t)myy_fs_test_cycles();
#else
    uint32_t n;__asm__ volatile("rdcycle %0":"=r"(n));return n;
#endif
}
static bool read_pair(void *ctx,uint64_t lba,uint8_t b[512]){probe_io *p=ctx;if(p->reads>=READ_LIMIT||((uint32_t)(cycles()-p->started))>=2560000000u){p->budget=true;return false;}unsigned n=0;sd_result r=sd_read_pair(p->card,lba,b,verify,&n);p->reads+=n;myy_rwdt_feed();return r==SD_OK;}
static unsigned lower(unsigned c){return c>='A'&&c<='Z'?c+32:c;}
static bool suffix(const char *s,const char *ext){unsigned n=0,k=0;while(s[n])n++;while(ext[k])k++;if(n<k)return false;for(unsigned i=0;i<k;i++)if(lower((uint8_t)s[n-k+i])!=(uint8_t)ext[i])return false;return true;}
static bool music(const char *s){return suffix(s,".wav")||suffix(s,".flac")||suffix(s,".mp3")||suffix(s,".ogg")||suffix(s,".m4a")||suffix(s,".aac")||suffix(s,".opus")||suffix(s,".dsf");}
static const char *signature(const uint8_t *b,unsigned n){if(n>=12&&b[0]=='R'&&b[1]=='I'&&b[2]=='F'&&b[3]=='F'&&b[8]=='W'&&b[9]=='A'&&b[10]=='V'&&b[11]=='E')return "WAV";if(n>=4&&b[0]=='f'&&b[1]=='L'&&b[2]=='a'&&b[3]=='C')return "FLAC";if(n>=3&&b[0]=='I'&&b[1]=='D'&&b[2]=='3')return "ID3";if(n>=4&&b[0]=='O'&&b[1]=='g'&&b[2]=='g'&&b[3]=='S')return "OGG";return "UNKNOWN";}
#ifndef MYY_SD_FAST_PROBE
#define MYY_SD_FAST_PROBE 1
#endif
#if MYY_SD_FAST_PROBE
/* Exclusive boot owner, 2 KiB read-ahead. Compare entire independently read
 * bursts before publication. No cache lines shared with the DMA bounce. */
static uint8_t burst[2048],burst_verify[2048];
typedef struct {sd_card *card;uint64_t start,base;unsigned valid,bursts,reads,hits;bool budget;sd_result error;} fast_io;
static uint64_t cycles64(void){
#ifdef MYY_FS_HOST_TEST
    return myy_fs_test_cycles();
#else
    uint32_t a,b,l;do{__asm__ volatile("rdcycleh %0":"=r"(a));__asm__ volatile("rdcycle %0":"=r"(l));__asm__ volatile("rdcycleh %0":"=r"(b));}while(a!=b);return ((uint64_t)a<<32)|l;
#endif
}
static bool fast_read(void *ctx,uint64_t lba,uint8_t out[512]){
    fast_io *p=ctx;
    if(lba>=p->card->sectors||!p->card->ready)return false;
    if(cycles64()-p->start>=UINT64_C(9600000000)||p->reads>=131072u){p->budget=true;return false;}
    if(p->valid&&lba>=p->base&&lba-p->base<p->valid)p->hits++;
    else{
        p->valid=0;uint64_t base=lba&~UINT64_C(3);unsigned n=p->card->sectors-base<4?(unsigned)(p->card->sectors-base):4;
        sd_result e;
        if(n==1){unsigned got=0;e=sd_read_pair(p->card,base,burst,burst_verify,&got);p->reads+=got;}
        else{
            e=sd_read_multi(p->card,sh_multi,base,n,burst);p->reads++;
            if(!e){e=sd_read_multi(p->card,sh_multi,base,n,burst_verify);p->reads++;}
            if(!e)for(unsigned i=0;i<n*512;i++)if(burst[i]!=burst_verify[i]){e=SD_MISMATCH;break;}
        }
        myy_rwdt_feed();if(e){p->error=e;p->card->ready=false;return false;}
        p->base=base;p->valid=n;p->bursts++;
    }
    unsigned off=(unsigned)(lba-p->base)*512;for(unsigned i=0;i<512;i++)out[i]=burst[off+i];return true;
}
static bool fast_file(sd_card *card,uint32_t oldhead,uint32_t oldtail){
    /* Check four sector addresses against legacy CMD17 before width change. */
    sd_result e=SD_OK;unsigned n;
    for(unsigned i=0;i<4&&!e;i++)e=sd_read_pair(card,i,burst+i*512,burst_verify+i*512,&n);
    uint32_t expected=sd_crc32(burst,2048);
    if(!e)e=sd_width4(card,sh_width);
    if(!e)e=sd_read_multi(card,sh_multi,0,4,burst_verify);
    if(!e){for(unsigned i=0;i<2048;i++)if(burst[i]!=burst_verify[i]){e=SD_MISMATCH;break;}}
    esp_rom_printf("MYYK SD FAST QUAL RESULT=%s ERR=%u WIDTH=4 BLOCKS=4 DIV=4 CMD18_CRC=%08x CMD17_CRC=%08x WRITE=0\n",e?"FAIL":"PASS",(unsigned)e,sd_crc32(burst_verify,2048),expected);
    if(e){
        sd_host *h=card->bus.ctx;
        esp_rom_printf("MYYK SD FAST DIAG CMD=%u PHASE=%u RAW=%08x IDSTS=%08x STATUS=%08x CARD_BYTES=%u HOST_BYTES=%u DES0=%08x WRITE=0\n",card->last_cmd,h->phase,h->raw,h->idsts,h->status,h->card_bytes,h->host_bytes,h->desc_flags);
        return false;
    }
    if(entry.size>UINT64_C(33554432)){esp_rom_printf("MYYK FS FULL RESULT=LIMIT REASON=SIZE_CAP WRITE=0\n");return true;}
    fast_io io={.card=card,.start=cycles64()};v.dev=(fs_device){&io,card->sectors,fast_read};v.cache_ok=false;
    fs_file f;fs_result r=fs_open(&v,&entry,&f);uint32_t crc=~0u;unsigned got=0,first=0,last=0;uint64_t bytes=0;
    if(!r)r=fs_read(&f,head,sizeof(head),&got);
    first=sd_crc32(head,got);crc=sd_crc32_update(crc,head,got);bytes=got;
    if(!r&&first!=oldhead)r=FS_FORMAT;
    while(!r&&bytes<entry.size){got=0;r=fs_read(&f,head,sizeof(head),&got);if(!r&&!got){r=FS_FORMAT;break;}crc=sd_crc32_update(crc,head,got);bytes+=got;myy_rwdt_feed();}
    uint64_t elapsed=cycles64()-io.start;
    if(!r)r=fs_seek(&f,entry.size>512?entry.size-512:0);
    /* Invalidate both levels to force new physical reads at the tail. */
    v.cache_ok=false;io.valid=0;
    if(!r)r=fs_read(&f,tail,sizeof(tail),&last);
    if(!r&&(bytes!=entry.size||last!=(entry.size<512?entry.size:512)||sd_crc32(tail,last)!=oldtail))r=FS_FORMAT;
    unsigned rate=elapsed?(unsigned)(bytes*UINT64_C(320000000)/elapsed):0;
    esp_rom_printf("MYYK FS FULL RESULT=%s ERR=%u SD_ERR=%u NAME=%s BYTES=%u CRC32=%08x HEAD_MATCH=%u TAIL_MATCH=%u BURSTS=%u DATA_CMDS=%u CACHE_HITS=%u ELAPSED_MS=%u LOGICAL_BPS=%u VERIFY=DOUBLE_READ BUDGET=%u WRITE=0\n",r?(io.budget?"LIMIT":"FAIL"):"PASS",(unsigned)r,(unsigned)io.error,entry.name,(unsigned)bytes,~crc,(unsigned)(first==oldhead),(unsigned)(last&&sd_crc32(tail,last)==oldtail),io.bursts,io.reads,io.hits,(unsigned)(elapsed/320000),rate,(unsigned)io.budget);
    if(r&&!io.budget){sd_host *h=card->bus.ctx;esp_rom_printf("MYYK SD FAST DIAG CMD=%u PHASE=%u RAW=%08x IDSTS=%08x STATUS=%08x CARD_BYTES=%u HOST_BYTES=%u DES0=%08x WRITE=0\n",card->last_cmd,h->phase,h->raw,h->idsts,h->status,h->card_bytes,h->host_bytes,h->desc_flags);}
    if(!r){reference_ok=true;reference_crc=~crc;reference_lba=v.heap+(uint64_t)(entry.first-2)*v.spc;}
    v.cache_ok=false;v.dev.ctx=0;v.dev.read=0; /* do not keep a stack-local context */
    return !r|| (io.budget&&card->ready);
}
#endif
/* False means the experimental fast path failed and caller must reinitialize. */
bool myy_s31_fs_probe(sd_card *card){
    reference_ok=false;
    probe_io io={.card=card,.started=cycles()};fs_result r=fs_mount(&v,(fs_device){&io,card->sectors,read_pair});
    esp_rom_printf("MYYK FS MOUNT RESULT=%s ERR=%u TYPE=%s PART=%u BASE=%u TOTAL_HI=%u TOTAL_LO=%u SPC=%u ROOT=%u CLUSTERS=%u READS=%u WRITE=0\n",r?(io.budget?"LIMIT":"FAIL"):"PASS",(unsigned)r,v.kind==2?"EXFAT":v.kind==1?"FAT32":"NONE",v.partition,(unsigned)v.base,(unsigned)(v.total>>32),(unsigned)v.total,v.spc,v.root,v.clusters,io.reads);
    if(r)return true;
    r=fs_root(&v,&dirs[0]);unsigned depth=0,entries=0,files=0,folders=0;bool found=false,limit=false;
#if MYY_SD_FAST_PROBE
    uint32_t oldhead=0,oldtail=0;
#endif
    while(!r&&entries<128){r=fs_next(&dirs[depth],&entry);if(r==FS_END){if(!depth){r=FS_OK;break;}depth--;r=FS_OK;continue;}if(r)break;entries++;if(entry.dir)folders++;else files++;
        if(entries<=24)esp_rom_printf("MYYK FS ENTRY DEPTH=%u DIR=%u CLUSTER=%u SIZE_HI=%u SIZE_LO=%u NAME=%s\n",depth,(unsigned)entry.dir,entry.first,(unsigned)(entry.size>>32),(unsigned)entry.size,entry.name);
        if(entry.dir){if(depth+1<DEPTH){bool cycle=false;for(unsigned i=0;i<=depth;i++)if(dirs[i].stream.first==entry.first)cycle=true;if(cycle){r=FS_CHAIN;break;}r=fs_dir_open(&v,&entry,&dirs[depth+1]);if(!r)depth++;}else limit=true;continue;}
        if(entry.size&&music(entry.name)){
            fs_file f;unsigned a=0,b=0,c=0;uint64_t off=entry.size>sizeof(tail)?entry.size-sizeof(tail):0;
            r=fs_open(&v,&entry,&f);if(!r)r=fs_read(&f,head,sizeof(head),&a);
            if(!r)r=fs_seek(&f,off);
            if(!r)r=fs_read(&f,tail,sizeof(tail),&b);
            uint32_t tail_crc=sd_crc32(tail,b);if(!r)r=fs_seek(&f,0);if(!r){v.cache_ok=false;r=fs_read(&f,tail,sizeof(tail),&c);}
            bool match=c==(a<512?a:512);for(unsigned i=0;i<c&&match;i++)if(head[i]!=tail[i])match=false;
            if(!r&&(!match||a!=(entry.size<sizeof(head)?entry.size:sizeof(head))||b!=(entry.size<sizeof(tail)?entry.size:sizeof(tail))))r=FS_FORMAT;
            esp_rom_printf("MYYK FS FILE RESULT=%s ERR=%u NAME=%s SIZE_HI=%u SIZE_LO=%u HEAD_BYTES=%u HEAD_CRC=%08x TAIL_BYTES=%u TAIL_CRC=%08x SEEK_REPEAT=%u SIGNATURE=%s CONTIG=%u\n",r?"FAIL":"PASS",(unsigned)r,entry.name,(unsigned)(entry.size>>32),(unsigned)entry.size,a,sd_crc32(head,a),b,tail_crc,(unsigned)match,signature(head,a),(unsigned)entry.contiguous);found=!r;
#if MYY_SD_FAST_PROBE
            oldhead=sd_crc32(head,a);oldtail=tail_crc;
#endif
            break;
        }
    }
    if(entries>=128)limit=true;
    esp_rom_printf("MYYK FS PROBE RESULT=%s ERR=%u ENTRIES=%u FILES=%u DIRS=%u MUSIC=%u READS=%u BUDGET=%u LIMITED=%u WRITE=0 SCOPE=BOOT_ONLY\n",r?(io.budget?"LIMIT":"FAIL"):found?"PASS":limit?"LIMIT":"NO_MUSIC",(unsigned)r,entries,files,folders,(unsigned)found,io.reads,(unsigned)io.budget,(unsigned)limit);
#if MYY_SD_FAST_PROBE
    if(found)return fast_file(card,oldhead,oldtail);
#endif
    return true;
}
