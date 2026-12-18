#define main fixture_main
#include "test_fs_ro.c"
#undef main
#include "sd_resident.h"
#include <stdarg.h>
static uint8_t media_cache[ST_LINES*ST_LINE_BYTES];
static unsigned commands, resets, shutdowns, div_now,width, fault, result_pass,result_fail, ready_blocks,ready_div;
static uint64_t ticks;
static unsigned session_count,session_requests,session_bytes;
static fs_entry selected;
static uint32_t wanted;
static unsigned checkpoint_calls;
static bool checkpoint(void){checkpoint_calls++;return true;}
static bool raw(void *p,uint64_t l,unsigned n,uint8_t *b){(void)p;commands++;for(unsigned j=0;j<n;j++)if(!rd(0,l+j,b+j*512))return false;return true;}
static sd_result command(void *p,unsigned i,uint32_t arg,sd_resp t,uint32_t r[4],uint8_t *out){(void)p;(void)t;r[0]=0;switch(i){case 55:r[0]=32;break;case 6:assert(arg==2);break;case 13:r[0]=0x900;break;case 17:if(!raw(0,arg,1,out))return SD_DATA;break;default:assert(0);}return SD_OK;}
bool sh_width(void *p,unsigned w){(void)p;width=w;return true;}
static bool clockfn(void *p,unsigned d0){(void)p;div_now=d0;return true;}
sd_result sh_multi(void *p,uint32_t l,unsigned n,uint32_t r[4],uint8_t *out){(void)p;assert(width==4&&n>=2&&n<=32);r[0]=0;if(fault==1&&n>4&&div_now==2)return SD_TIMEOUT;if(fault==2&&n>4)return SD_DATA;if(!raw(0,l,n,out))return SD_DATA;return SD_OK;}
#if MYY_SD_ASYNC_PROBE
/* Test the actual resident qualifier's scheduling and fallback separately
 * from the actual SDHOST state machine tested in test_sd_native.c. */
static unsigned async_fault,async_reads,async_polls,async_delays,async_blocks;
static bool replace_card;
static uint64_t async_lba;
static sd_host async_host;
static sd_card *async_card;
static void async_delay(void *p,unsigned us){(void)p;assert(us==10);async_delays++;}
sd_result sh_async_begin(sd_host *h,sd_card *c,uint64_t l,unsigned n,uint32_t t){
    (void)t;assert(h==&async_host&&c->ready&&n>=1&&n<=32);async_card=c;async_lba=l;async_blocks=n;async_polls=0;return SD_OK;
}
sh_async_status sh_async_poll(sd_host *h,uint32_t t){
    (void)t;assert(h==&async_host);return ++async_polls<3?SH_ASYNC_PENDING:async_fault==1?SH_ASYNC_FAILED:SH_ASYNC_DONE;
}
sd_result sh_async_finish(sd_host *h,uint8_t *out,unsigned n){
    assert(h==&async_host&&n>=async_blocks*512u);async_reads++;
    if(async_fault==1){async_card->ready=false;return SD_TIMEOUT;}
    assert(raw(0,async_lba,async_blocks,out));if(async_fault==2)out[0]^=1;return SD_OK;
}
#endif
static bool reset_card(sd_card *c){resets++;width=1;div_now=4;c->ready=true;c->sectors=capacity;c->rca=0x12340000;c->high_capacity=true;c->bus.command=command;c->bus.clock=clockfn;
#if MYY_SD_ASYNC_PROBE
    async_host.delay=async_delay;c->bus.ctx=&async_host;
    if(replace_card)c->cid[0]^=1u;
#endif
    return true;}
static void off(void){shutdowns++;}
uint64_t myy_storage_test_cycles(void){return ticks+=32000;}
bool myy_fs_reference(fs_entry *e0,uint32_t *crc,uint64_t *lba){*e0=selected;*crc=wanted;*lba=606;return true;}
int esp_rom_printf(const char *fmt,...){char line[2048];va_list ap;va_start(ap,fmt);int n=vsnprintf(line,sizeof(line),fmt,ap);va_end(ap);if(strstr(line,"STORAGE RESIDENT RESULT=PASS")){result_pass++;char exp[40];snprintf(exp,sizeof(exp),"CRC32=%08x EXPECT=%08x",wanted,wanted);assert(strstr(line,exp));}if(strstr(line,"STORAGE RESIDENT RESULT=FAIL"))result_fail++;if(strstr(line,"STORAGE RESIDENT READY")){assert(sscanf(line,"MYYK STORAGE RESIDENT READY WIDTH=4 DIV=%u BLOCKS=%u",&ready_div,&ready_blocks)==2);}if(strstr(line,"SD HIRES SESSION DONE=")){unsigned polls,hi;assert(sscanf(line,"MYYK SD HIRES SESSION DONE=%u POLLS=%u BYTES_LO=%u BYTES_HI=%u",&session_requests,&polls,&session_bytes,&hi)==4&&hi==0);session_count++;}return n;}
static void make(void){reset();ex_case(0);exset(at(601),name,9,8,40001,40001,3,false);uint32_t crc=~0u;for(unsigned j=0;j<79;j++){uint8_t *b=at(606+j);for(unsigned k=0;k<512;k++)b[k]=(uint8_t)(j*17+k*7);unsigned n=40001-j*512<512?40001-j*512:512;crc=sd_crc32_update(crc,b,n);}wanted=~crc;assert(!fs_mount(&v,(fs_device){0,capacity,rd}));assert(!fs_root(&v,&d));assert(!fs_next(&d,&e));assert(!fs_dir_open(&v,&e,&d));assert(!fs_next(&d,&selected));}
int main(void){
    make();st_service s={0};uint32_t h[4],next;unsigned got;
    assert(!st_mount(&s,0,capacity,raw,media_cache,32));for(unsigned i=0;i<4;i++)assert(!st_open(&s,&selected,&h[i]));assert(st_open(&s,&selected,&next)==FS_RANGE);
    assert(!st_read(&s,h[0],buf,100,&got)&&got==100);assert(!st_seek(&s,h[1],513));assert(!st_read(&s,h[1],buf,3,&got)&&got==3&&buf[0]==24);assert(!st_close(&s,h[0]));assert(!st_open(&s,&selected,&next)&&next!=h[0]);assert(st_read(&s,h[0],buf,1,&got)==FS_RANGE);
    assert(!st_mount(&s,0,capacity,raw,media_cache,32));assert(st_seek(&s,h[1],0)==FS_RANGE);assert(!st_open(&s,&selected,&next));fail_lba=606;assert(st_read(&s,next,buf,32,&got)==FS_IO&&!s.online&&s.fault);assert(st_seek(&s,next,0)==FS_RANGE);
    for(fault=0;fault<5;fault++){
        make();resets=shutdowns=result_pass=result_fail=ready_div=ready_blocks=0;ticks=0;sd_card c={.sectors=capacity};
        assert(myy_sd_resident_attach(&c,reset_card,off)&&myy_sd_resident_pending());assert(ready_div==(fault==1||fault==2?4:2));assert(ready_blocks==(fault==2?4:32));assert(resets>=2);
        if(fault==3)fail_lba=640;
        if(fault==4)at(640)[0]^=1;
        unsigned loops=0;while(myy_sd_resident_pending()&&loops++<10)myy_sd_resident_step();assert(!myy_sd_resident_pending());
        if(fault>=3)assert(result_fail==1&&shutdowns==1&&!myy_sd_resident_service());else assert(result_pass==1&&!shutdowns&&myy_sd_resident_service());
    }
    /* Concurrent mode must not print results while the PCM suite runs. */
    fault=0;make();resets=shutdowns=result_pass=result_fail=checkpoint_calls=0;ticks=0;
    sd_card c={.sectors=capacity};assert(myy_sd_resident_attach(&c,reset_card,off));
    while(myy_sd_resident_pending())myy_sd_resident_step_mode(true,checkpoint);
    assert(checkpoint_calls>=79&&result_pass==0&&result_fail==0&&myy_sd_resident_service());
    myy_sd_resident_report();assert(result_pass==1);myy_sd_resident_report();assert(result_pass==1);
    myy_sd_resident_abort();assert(!myy_sd_resident_service()&&shutdowns==1);
    make();c.sectors=capacity;assert(myy_sd_resident_attach(&c,reset_card,off));
    myy_sd_resident_step_mode(true,checkpoint);myy_sd_resident_abort();assert(!myy_sd_resident_pending()&&!myy_sd_resident_service()&&result_fail==0);
    myy_sd_resident_report();assert(result_fail==1&&shutdowns==2);
    make();fault=0;c.sectors=capacity;assert(myy_sd_resident_mount_normal(&c,reset_card,off));
    assert(!myy_sd_resident_pending()&&myy_sd_resident_service());
    myy_sd_resident_abort();assert(!myy_sd_resident_service());
#if MYY_SD_ASYNC_PROBE
    for(async_fault=0;async_fault<3;async_fault++){
        make();fault=0;resets=async_reads=async_delays=0;c.sectors=capacity;
        assert(myy_sd_resident_mount_normal(&c,reset_card,off)&&myy_sd_resident_service());
        assert(async_reads==(async_fault?1u:4u)&&async_delays==2*async_reads);
        assert(resets==(async_fault?3u:2u));
        myy_sd_resident_abort();
    }
#if MYY_SD_ASYNC_PLAY && MYY_NORMAL_PLAYER
    /* Actual runtime coordinator: qualified boot, independent windows, demand join,
     * drain at transition, failed read not published and no later sync access. */
    make();async_fault=0;fault=0;c.sectors=capacity;
    assert(myy_sd_resident_mount_normal(&c,reset_card,off));
    st_service *live=myy_sd_resident_service();assert(live&&live->ahead_cache&&myy_sd_resident_async_can_start());
    assert(!st_open(live,&selected,&next));
    assert(!st_read(live,next,buf,32,&got)&&got==32);
    uint64_t planned;unsigned count;assert(st_ahead_plan_file(live,next,&planned,&count));
    unsigned reads0=async_reads,cmd0=commands,generation0=live->cache_generation;
    myy_sd_resident_async_prefetch(next,0,0);
    assert(async_polls==1u&&live->cache_generation==generation0); /* immediate poll, no premature publish */
    assert(myy_sd_resident_async_poll()==MYY_SD_AHEAD_PENDING&&!myy_sd_resident_async_can_start());
    assert(myy_sd_resident_async_defer(30,48000)&&myy_sd_resident_async_defer(24,48000));
    assert(!myy_sd_resident_async_defer(23,48000)&&!myy_sd_resident_async_defer(33,48000));
    myy_sd_resident_async_prefetch(next,0,0); /* no second outstanding request */
    assert(async_reads==reads0&&commands==cmd0);
    /* Model a 176-ms DAC safe close. Continue polling the existing SD read
     * during the silence wait, instead of recording the whole DAC wait as
     * SD wall latency. No new requests are launched by the poll loop. */
    uint64_t wait_begin=ticks;
    while(ticks-wait_begin<176000u*320ull){
        ticks+=32000u;
        assert(myy_sd_resident_async_poll()!=MYY_SD_AHEAD_ERROR);
    }
    assert(myy_sd_resident_async_drain());
    assert(myy_sd_resident_async_admit(32,48000));
    puts("PASS 176ms DAC wait with continued SD polling preserves admission");
    assert(!myy_sd_resident_async_defer(30,48000));
    assert(async_reads==reads0+1&&live->ahead[0].valid&&live->ahead[0].base==planned);
    assert(live->cache_generation==generation0+1u);puts("PASS initial SD poll and exactly one verified cache publication");
    unsigned before=commands;uint64_t off0=(planned-606u)*512u;
    assert(!st_seek(live,next,off0)&&!st_read(live,next,buf,32,&got)&&got==32);
    assert(!memcmp(buf,at((unsigned)planned),32)&&commands==before);
    /* Force an unfilled read-ahead plan in a second line, demand must join
     * the active transfer rather than launch an overlapping SD command. */
    live->ahead[0].valid=false;live->volume.cache_ok=false;assert(!st_seek(live,next,off0));
    assert(st_ahead_plan_file(live,next,&planned,&count));
    myy_sd_resident_async_prefetch(next,0,0);before=commands;reads0=async_reads;
    off0=(planned-606u)*512u;
    assert(!st_seek(live,next,off0)&&!st_read(live,next,buf,32,&got)&&got==32);
    assert(commands==before+1&&async_reads==reads0+1&&!memcmp(buf,at((unsigned)planned),32));
    /* Distinct next track prefix while a current window is retained. */
    fs_entry future=selected;future.first=100;future.size=future.valid=40001;
    live->ahead[0].valid=true;assert(st_ahead_plan_entry(live,&future,&planned,&count));
    myy_sd_resident_async_prefetch(next,&future,0);assert(myy_sd_resident_async_drain());
    assert(live->ahead[1].valid&&live->ahead[1].base==planned);
    uint64_t old_base=planned,target=32768u;
    assert(st_ahead_plan_entry_at(live,&future,target,&planned,&count)&&planned!=old_base);
    myy_sd_resident_async_prefetch(next,&future,target);assert(myy_sd_resident_async_drain());
    assert(live->ahead[1].valid&&live->ahead[1].base==planned&&async_lba==planned);
    puts("PASS resident coordinator passes nonzero successor offset to async host");
    live->ahead[0].valid=false;live->ahead[1].valid=false;async_fault=1;
    myy_sd_resident_async_prefetch(next,0,0);
    assert(!myy_sd_resident_async_drain()&&!myy_sd_resident_service());
    assert(!live->ahead[0].valid&&!live->ahead[1].valid);
    assert(st_read(live,next,buf,32,&got)==FS_RANGE);
    assert(myy_sd_resident_async_recover_idle());
    assert(myy_sd_resident_service()==live&&!myy_sd_resident_async_can_start());
    assert(st_read(live,next,buf,32,&got)==FS_RANGE); /* stale generation */
    assert(!st_open(live,&selected,&next)&&!st_read(live,next,buf,32,&got)&&got==32);
    assert(!myy_sd_resident_async_recover_idle());
    myy_sd_resident_abort();
    make();async_fault=0;replace_card=false;c.sectors=capacity;
    assert(myy_sd_resident_mount_normal(&c,reset_card,off));
    live=myy_sd_resident_service();assert(!st_open(live,&selected,&next));
    async_fault=1;myy_sd_resident_async_prefetch(next,0,0);
    assert(!myy_sd_resident_async_drain());replace_card=true;
    unsigned reset_count=resets;
    assert(!myy_sd_resident_async_recover_idle()&&!myy_sd_resident_service());
    assert(resets==reset_count+1u&&!myy_sd_resident_async_recover_idle());
    assert(resets==reset_count+1u);replace_card=false;
    /* Actual high-rate coordinator: fill several dedicated windows and
     * verify that a failed asynchronous read invalidates every window. */
    make();async_fault=0;c.sectors=capacity;
    assert(myy_sd_resident_mount_normal(&c,reset_card,off));
    live=myy_sd_resident_service();assert(!st_open(live,&selected,&next));
    assert(st_hires_supported(live,next));
    myy_sd_resident_hires_session_begin();
    unsigned hi_reads=0;while(myy_sd_resident_hires_prefetch(next)){
        assert(!myy_sd_resident_hires_prefetch(next));
        assert(myy_sd_resident_async_drain());hi_reads++;assert(hi_reads<=ST_HIRES_LINES);
    }
    assert(hi_reads>=2u);assert(st_hires_ready(live,next,40001));
    myy_sd_resident_hires_session_report();assert(session_count==1&&session_requests==hi_reads&&session_bytes>0);
    myy_sd_resident_hires_session_begin();myy_sd_resident_hires_session_report();
    assert(session_count==2&&!session_requests&&!session_bytes);puts("PASS independent high-rate session deltas");
    uint8_t high_out[1536];unsigned hi_pos=0,hi_cmds=commands;
    while(hi_pos<40001u){unsigned take=40001u-hi_pos;if(take>sizeof high_out)take=sizeof high_out;
        assert(st_hires_read(live,next,high_out,take));
        for(unsigned k=0;k<take;k++){unsigned off=hi_pos+k;assert(high_out[k]==(uint8_t)(off/512u*17u+off%512u*7u));}
        hi_pos+=take;
    }
    assert(commands==hi_cmds&&!myy_sd_resident_hires_prefetch(next));
    assert(!st_seek(live,next,0));for(unsigned i=0;i<ST_AHEAD_LINES;i++)live->ahead[i].valid=false;
    for(unsigned i=0;i<ST_LINES;i++)live->line[i].valid=false;
    async_fault=1;assert(myy_sd_resident_hires_prefetch(next));assert(!myy_sd_resident_async_drain());
    for(unsigned i=0;i<ST_AHEAD_LINES;i++)assert(!live->ahead[i].valid);
    assert(!st_hires_ready(live,next,1)&&!myy_sd_resident_service());
    puts("PASS high-rate resident coordinator: multiple windows, exclusive request, exact read, EOF, error invalidates all windows");
    make();async_fault=2;c.sectors=capacity;assert(myy_sd_resident_mount_normal(&c,reset_card,off));
    assert(myy_sd_resident_service()&&!myy_sd_resident_service()->ahead_cache&&!myy_sd_resident_async_can_start());
    myy_sd_resident_abort();
    puts("PASS runtime coordinator: exclusive async read, two independent windows, demand join, drain, fail-closed, one-shot same-card sync recovery, different CID rejection and qualification fallback");
#endif
    puts("PASS actual resident split-phase boot qualifier: double comparison, timeout and mismatch reset to qualified sync mode");
#endif
    puts("PASS normal storage mount: double-read LBA0..31 qualification, mount without reference file or full-file job");
    puts("PASS concurrent resident CRC checkpoints, deferred one-shot report, aborted handle invalidation");
    puts("PASS resident storage: four handles, stale generation/remount, cache fault invalidation, 40,001-byte CRC, div2 and chain fallback, I/O fail-closed");
}
