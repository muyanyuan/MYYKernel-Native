#include "sd_resident.h"
#include "ahead_policy.h"
#ifdef MYY_STORAGE_HOST_TEST
extern uint64_t myy_storage_test_cycles(void);
#define EXT
static void myy_rwdt_feed(void){}
#else
#include "watchdog_probe.h"
#include "esp_attr.h"
#define EXT EXT_RAM_BSS_ATTR
#endif
extern int esp_rom_printf(const char *,...) __attribute__((format(printf,1,2)));
extern bool myy_fs_reference(fs_entry *,uint32_t *,uint64_t *);
#ifndef MYY_SD_ASYNC_PROBE
#define MYY_SD_ASYNC_PROBE 0
#endif
#ifndef MYY_SD_ASYNC_PLAY
#define MYY_SD_ASYNC_PLAY 0
#endif
#ifndef MYY_SD_CLOCK_DIV1
#define MYY_SD_CLOCK_DIV1 0
#endif
static EXT uint8_t cache[ST_LINES*ST_LINE_BYTES];
static EXT _Alignas(4) uint8_t work[ST_LINE_BYTES],reference[ST_LINE_BYTES];
#if MYY_NORMAL_PLAYER
static EXT uint8_t prime_cache[ST_PRIME_LINES*ST_LINE_BYTES];
#endif
#if MYY_SD_ASYNC_PLAY && MYY_SD_ASYNC_PROBE && MYY_NORMAL_PLAYER
#define PLAY_AHEAD 1
static EXT _Alignas(4) uint8_t ahead_cache[ST_AHEAD_LINES*ST_LINE_BYTES];
static bool ahead_enabled,ahead_pending,ahead_failed;
static unsigned ahead_slot,ahead_count,ahead_started,ahead_done,ahead_join,ahead_error,ahead_max_us,ahead_next,ahead_deferred;
static uint64_t ahead_base,ahead_begin_cycles;
static unsigned ahead_max_total_us,ahead_slow,ahead_rejected,ahead_max_join_us;
static uint64_t ahead_last_poll_cycles;
static unsigned ahead_req_gap_us,ahead_gap_max_us,ahead_slow_gap_max_us,ahead_slow_last_us,ahead_slow_last_gap_us;
static bool recovery_attempted;
/* Fast high-rate reads only; counts are boot cumulative, successful requests. */
static uint64_t fast_bytes,fast_service_cycles,fast_first,fast_last;
static unsigned fast_done,fast_polls;
static uint64_t session_bytes0,session_cycles0,session_wall0;
static unsigned session_done0,session_polls0;
static bool (*reset_saved)(sd_card *);
static uint32_t recovery_cid[4],recovery_volume;
static uint64_t recovery_sectors;
#else
#define PLAY_AHEAD 0
#endif
static st_service service;
/* Current mount only: hardware SD/I2S admission, NOT a decode result. */
static bool card_path_qualified;
bool myy_sd_resident_flac32_ready(void){return card_path_qualified&&myy_sd_resident_async_can_start();}
static fs_entry music;
static sd_card *card;
static void (*poweroff)(void);
static unsigned clock_div,blocks,job,steps,max_step;
static uint32_t handle,expected,crc;
static uint64_t bytes,start,active,qual_lba;
static bool report_pending,report_concurrent;
static fs_result report_result;
static uint64_t report_end;
static uint64_t now(void){
#ifdef MYY_STORAGE_HOST_TEST
    return myy_storage_test_cycles();
#else
    uint32_t a,b,l;do{__asm__ volatile("rdcycleh %0":"=r"(a));__asm__ volatile("rdcycle %0":"=r"(l));__asm__ volatile("rdcycleh %0":"=r"(b));}while(a!=b);return ((uint64_t)a<<32)|l;
#endif
}
static bool read_blocks(void *p,uint64_t lba,unsigned n,uint8_t *out){
    sd_card *c=p;
#if PLAY_AHEAD
    if(ahead_pending){
        ahead_join++;uint64_t join_begin=now();
        bool joined=myy_sd_resident_async_drain();
        unsigned join_us=(unsigned)((now()-join_begin)/320u);
        if(join_us>ahead_max_join_us)ahead_max_join_us=join_us;
        if(!joined)return false;
        if(st_ahead_copy(&service,lba,n,out))return true;
    }
    if(ahead_failed)return false;
#endif
    sd_result r=n==1?sd_read(c,lba,out):sd_read_multi(c,sh_multi,lba,n,out);myy_rwdt_feed();return r==SD_OK;
}
/* Exact comparison; word loads only when both pointers are aligned.
 * may_alias keeps the byte-backed DMA buffers legal under strict aliasing. */
typedef uint32_t compare_word __attribute__((may_alias));
static bool same(const uint8_t *a,const uint8_t *b,unsigned n){
    unsigned i=0;
    if(!(((uintptr_t)a|(uintptr_t)b)&3u)){
        for(;n-i>=4u;i+=4u)if(*(const compare_word *)(a+i)!=*(const compare_word *)(b+i))return false;
    }
    for(;i<n;i++)if(a[i]!=b[i])return false;
    return true;
}
/* Each candidate covers the same physical file-head sectors with independent
 * baseline data, not merely all-zero LBA0 padding. */
static bool candidate(unsigned d,unsigned n){
    bool ok=card->bus.clock(card->bus.ctx,d);if(!ok)card->ready=false;for(unsigned i=0;i<32&&ok;i+=n){ok=read_blocks(card,qual_lba+i,n,work+i*512);}
    if(ok)ok=same(work,reference,sizeof(reference));
    esp_rom_printf("MYYK SD RESIDENT QUAL RESULT=%s DIV=%u BLOCKS=%u CRC32=%08x EXPECT=%08x WRITE=0\n",ok?"PASS":"FAIL",d,n,ok?(unsigned)sd_crc32(work,sizeof(work)):0u,(unsigned)sd_crc32(reference,sizeof(reference)));
    return ok;
}
#if MYY_SD_ASYNC_PROBE
/* Boot-only, before mount or any audio. The split-phase driver itself never
 * delays; this qualifier supplies time and schedules its next poll. */
static bool async_candidate_run(unsigned n,unsigned passes,bool (*checkpoint)(void)){
    sd_host *h=card->bus.ctx;
    unsigned polls=0,reads=0,max_poll_us=0;
    uint64_t begin=now();sd_result e=SD_OK;
    for(unsigned pass=0;pass<passes;pass++){
        if(checkpoint)(void)checkpoint();
        h->async.fast=n==32u;
        e=sh_async_begin(h,card,qual_lba,n,(uint32_t)(now()/320u));
        if(e)break;
        sh_async_status st;
        do{
            if(checkpoint)(void)checkpoint();
            uint64_t poll_start=now();
            st=sh_async_poll(h,(uint32_t)(poll_start/320u));polls++;
            unsigned poll_us=(unsigned)((now()-poll_start)/320u);
            if(poll_us>max_poll_us)max_poll_us=poll_us;
            if(st==SH_ASYNC_PENDING){h->delay(h->arg,10);myy_rwdt_feed();}
        }while(st==SH_ASYNC_PENDING);
        e=sh_async_finish(h,work,sizeof(work));
        if(checkpoint)(void)checkpoint();
        if(e)break;
        reads++;
        /* Keep the muted DMA checkpoint serviced during CPU comparison. */
        for(unsigned off=0;off<n*512u;off+=512u){
            if(!same(work+off,reference+off,512u)){e=SD_MISMATCH;card->ready=false;break;}
            if(checkpoint)(void)checkpoint();
        }
        if(e)break;
    }
    if(!checkpoint)esp_rom_printf("MYYK SD ASYNC QUAL RESULT=%s BLOCKS=%u READS=%u POLLS=%u US=%u MAX_POLL_US=%u ERR=%u WRITE=0 SCOPE=BOOT_ONLY\n",e?"FAIL":"PASS",n,reads,polls,(unsigned)((now()-begin)/320u),max_poll_us,(unsigned)e);
    return e==SD_OK;
}
static bool async_candidate(unsigned n){return async_candidate_run(n,2u,0);}
#if MYY_NORMAL_PLAYER && MYY_SD_AUDIO_OVERLAP && !defined(MYY_STORAGE_HOST_TEST)
extern bool myy_s31_i2s_sd_overlap_qualify(unsigned,bool (*)(bool (*)(void)));
static bool overlap_sd_ok;
static unsigned overlap_sd_passes;
static bool overlap_read_test(bool (*checkpoint)(void)){
    overlap_sd_ok=async_candidate_run(blocks,overlap_sd_passes,checkpoint);
    return overlap_sd_ok;
}


#endif
#endif
static bool attach(sd_card *c,bool (*reset)(sd_card *),void (*shutdown)(void),bool normal){
    card=c;poweroff=shutdown;job=0;report_pending=false;card_path_qualified=false;st_offline(&service);
    #if PLAY_AHEAD
    ahead_enabled=ahead_pending=ahead_failed=false;
    ahead_started=ahead_done=ahead_join=ahead_error=ahead_max_us=ahead_next=ahead_deferred=0;
    ahead_max_total_us=ahead_slow=ahead_rejected=ahead_max_join_us=0;
    ahead_last_poll_cycles=0;ahead_req_gap_us=ahead_gap_max_us=ahead_slow_gap_max_us=ahead_slow_last_us=ahead_slow_last_gap_us=0;
    fast_bytes=fast_service_cycles=fast_first=fast_last=0;fast_done=fast_polls=0;
    recovery_attempted=false;reset_saved=reset;
#endif
    qual_lba=0;
    if(!c||!reset||!shutdown||(!normal&&!myy_fs_reference(&music,&expected,&qual_lba))||qual_lba>=c->sectors||c->sectors-qual_lba<32){esp_rom_printf("MYYK STORAGE RESIDENT RESULT=SKIP REASON=NO_FULL_REFERENCE\n");return false;}
    uint64_t sectors=c->sectors;
    if(!reset(c)||c->sectors!=sectors)return false;
    for(unsigned i=0;i<32;i++){unsigned count=0;if(sd_read_pair(c,qual_lba+i,reference+i*512,work,&count))return false;myy_rwdt_feed();}
    if(sd_width4(c,sh_width)||!candidate(4,4))return false;
    clock_div=4;blocks=4;
    if(candidate(4,32)){blocks=32;if(candidate(2,32)){clock_div=2;
#if MYY_SD_CLOCK_DIV1
        if(candidate(1,32))clock_div=1;
#endif
    }}
    /* Reinitialize even after successful candidates: last candidate may have
     * failed with an uncertain card state. Recover only the last proven mode. */
    if(!reset(c)||c->sectors!=sectors||sd_width4(c,sh_width)||!candidate(clock_div,blocks)){
        clock_div=4;blocks=4;
        if(!reset(c)||c->sectors!=sectors||sd_width4(c,sh_width)||!candidate(clock_div,blocks))return false;
    }
#if MYY_SD_ASYNC_PROBE
    bool async_ok=normal&&async_candidate(1)&&async_candidate(blocks);
#if MYY_NORMAL_PLAYER && MYY_SD_AUDIO_OVERLAP && !defined(MYY_STORAGE_HOST_TEST)
    if(async_ok){
        const unsigned rates[]={48000u,192000u,384000u};
        for(unsigned i=0;i<3u&&async_ok;i++){
            overlap_sd_passes=128u; /* ~440 ms at 32 blocks; bounded read-only test. */
            overlap_sd_ok=true; /* If I2S cannot start, SD has not been touched. */
            bool overlap_ok=myy_s31_i2s_sd_overlap_qualify(rates[i],overlap_read_test);
            esp_rom_printf("MYYK SD I2S OVERLAP QUAL=%s RATE=%u SD_OK=%u WRITE=0 PLAYER32=OFF\n",overlap_ok?"PASS":"UNQUALIFIED",rates[i],(unsigned)overlap_sd_ok);
            if(rates[i]==384000u)card_path_qualified=overlap_ok&&overlap_sd_ok;
            if(!overlap_sd_ok)async_ok=false; /* existing reset + synchronous fallback */
            myy_rwdt_feed();
        }
    }

#endif
    if(normal&&!async_ok){
        /* Failure must not leak uncertain card state into filesystem mount. */
        bool recovered=reset(c)&&c->sectors==sectors&&!sd_width4(c,sh_width)&&candidate(clock_div,blocks);
        esp_rom_printf("MYYK SD ASYNC FALLBACK RESULT=%s MODE=SYNC WRITE=0\n",recovered?"PASS":"FAIL");
        if(!recovered)return false;
    }
#endif
    if(st_mount(&service,c,c->sectors,read_blocks,cache,blocks)||(!normal&&st_open(&service,&music,&handle))){st_offline(&service);return false;}
    #if MYY_NORMAL_PLAYER
    if(normal)st_prime_attach(&service,prime_cache);
#endif
#if PLAY_AHEAD
    if(async_ok){
        st_ahead_attach(&service,ahead_cache);ahead_enabled=true;
        recovery_sectors=c->sectors;
        for(unsigned i=0;i<4u;i++)recovery_cid[i]=c->cid[i];
        /* Snapshot the mounted volume identity before runtime I/O. */
        uint32_t d[]={service.volume.serial,(uint32_t)service.volume.base,(uint32_t)(service.volume.base>>32),(uint32_t)service.volume.total,(uint32_t)(service.volume.total>>32),service.volume.kind,service.volume.spc};
        recovery_volume=sd_crc32((const uint8_t*)d,sizeof d);
    }
    if(normal)esp_rom_printf("MYYK SD ASYNC PLAY ENABLED=%u WINDOWS=2 WINDOW_BYTES=16384 MODE=COOPERATIVE HIRES_WINDOWS=%u HIRES_FAST=1 WRITE=0\n",(unsigned)ahead_enabled,ST_HIRES_LINES);
#endif
    crc=~0u;bytes=active=steps=max_step=0;job=normal?2:1;start=0;
    esp_rom_printf("MYYK STORAGE RESIDENT READY WIDTH=4 DIV=%u BLOCKS=%u CACHE=%u HANDLES=%u OWNER=CORE0 VERIFY=SINGLE_READ WRITE=0\n",clock_div,blocks,(unsigned)sizeof(cache),ST_HANDLES);
    if(normal){
        esp_rom_printf("MYYK STORAGE NORMAL RESULT=PASS QUAL=LBA0_32_DOUBLE_AND_MOUNT FULL_FILE=SKIP WRITE=0\n");
        esp_rom_printf("MYYK FLAC32 RESIDENT ADMISSION=%s SD_I2S=%u ASYNC_IDLE=%u DECODE=NOT_TESTED OUTPUT=MUTED_ONLY WIRE=UNVERIFIED\n",
            myy_sd_resident_flac32_ready()?"READY":"BLOCKED",(unsigned)card_path_qualified,(unsigned)myy_sd_resident_async_can_start());
    }
    return true;
}
bool myy_sd_resident_attach(sd_card *c,bool (*reset)(sd_card *),void (*shutdown)(void)){return attach(c,reset,shutdown,false);}
bool myy_sd_resident_mount_normal(sd_card *c,bool (*reset)(sd_card *),void (*shutdown)(void)){return attach(c,reset,shutdown,true);}
bool myy_sd_resident_pending(void){return job==1;}
void myy_sd_resident_step_mode(bool concurrent,bool (*checkpoint)(void)){
    if(job!=1)return;
    uint64_t t=now();if(!start)start=t;unsigned got=0;
    /* A fragmented stream can require one FAT lookup per cluster. Keep
     * diagnostic work small in that case, instead of issuing many bursts. */
    fs_result r=st_read(&service,handle,work,music.contiguous?sizeof(work):512,&got);
    if(!r&&got){
        for(unsigned off=0;off<got;){unsigned n=got-off>512u?512u:got-off;crc=sd_crc32_update(crc,work+off,n);off+=n;if(checkpoint)(void)checkpoint();}
        bytes+=got;
    }
    uint64_t end=now(),dt=end-t;active+=dt;steps++;if(dt>max_step)max_step=(unsigned)dt;
    if(r||!got||bytes>=music.size||end-start>UINT64_C(320000000)*120){
        if(!r&&bytes!=music.size)r=FS_IO;
        if(!r&&~crc!=expected)r=FS_FORMAT;
        if(st_close(&service,handle)&&!r)r=FS_IO;
        bool ok=r==FS_OK;
        report_pending=true;report_concurrent=concurrent;report_result=r;report_end=end;
        job=ok?2:3;if(!ok){st_offline(&service);poweroff();}
        if(!concurrent)myy_sd_resident_report();
    }
    myy_rwdt_feed();
}
void myy_sd_resident_report(void){
    if(!report_pending)return;
    report_pending=false;
    unsigned bps=active?(unsigned)(bytes*UINT64_C(320000000)/active):0;
    unsigned wall=report_end-start?(unsigned)(bytes*UINT64_C(320000000)/(report_end-start)):0;
    esp_rom_printf("MYYK STORAGE RESIDENT RESULT=%s ERR=%u BYTES=%u CRC32=%08x EXPECT=%08x STEPS=%u COMMANDS=%u CACHE_HITS=%u ACTIVE_BPS=%u WALL_BPS=%u MAX_STEP_US=%u DIV=%u BLOCKS=%u WRITE=0 SCOPE=%s\n",report_result==FS_OK?"PASS":"FAIL",(unsigned)report_result,(unsigned)bytes,(unsigned)~crc,(unsigned)expected,steps,service.commands,service.hits,bps,wall,max_step/320,clock_div,blocks,report_concurrent?"CONCURRENT_384K":"POST_AUDIO");
}
void myy_sd_resident_step(void){myy_sd_resident_step_mode(false,0);}
void myy_sd_resident_abort(void){if(job==1||job==2){(void)myy_sd_resident_async_drain();if(job==1){report_pending=true;report_result=FS_IO;report_end=now();report_concurrent=true;}job=3;st_offline(&service);if(poweroff)poweroff();}}
st_service *myy_sd_resident_service(void){return job==2&&service.online?&service:0;}

bool myy_sd_resident_identity(uint32_t *a,uint32_t *b){if(!a||!b||!card||!myy_sd_resident_service())return false;*a=sd_crc32((const uint8_t*)card->cid,sizeof card->cid);uint32_t d[]={service.volume.serial,(uint32_t)service.volume.base,(uint32_t)(service.volume.base>>32),(uint32_t)service.volume.total,(uint32_t)(service.volume.total>>32),service.volume.kind,service.volume.spc};*b=sd_crc32((const uint8_t*)d,sizeof d);return true;}

unsigned myy_sd_resident_async_poll(void){
#if PLAY_AHEAD
    if(ahead_failed)return MYY_SD_AHEAD_ERROR;
    if(!ahead_pending)return MYY_SD_AHEAD_IDLE;
    sd_host *h=card->bus.ctx;
    uint64_t start_poll=now();
    unsigned gap=(unsigned)((start_poll-ahead_last_poll_cycles)/320u);ahead_last_poll_cycles=start_poll;
    if(gap>ahead_req_gap_us)ahead_req_gap_us=gap;
    if(gap>ahead_gap_max_us)ahead_gap_max_us=gap;
    if(h->async.fast)fast_polls++;
    sh_async_status status=sh_async_poll(h,(uint32_t)(start_poll/320u));
    if(status!=SH_ASYNC_PENDING){
        sd_result e=sh_async_finish(h,ahead_cache+ahead_slot*ST_LINE_BYTES,ST_LINE_BYTES);
        ahead_pending=false;
        unsigned total=(unsigned)((now()-ahead_begin_cycles)/320u);
        if(total>ahead_max_total_us)ahead_max_total_us=total;
        if(total>12000u){ahead_slow++;ahead_slow_last_us=total;ahead_slow_last_gap_us=ahead_req_gap_us;
            if(ahead_req_gap_us>ahead_slow_gap_max_us)ahead_slow_gap_max_us=ahead_req_gap_us;}
        if(status!=SH_ASYNC_DONE||e){
            ahead_error++;ahead_failed=true;ahead_enabled=false;
            st_offline(&service);
            esp_rom_printf("MYYK SD ASYNC PLAY RESULT=FAIL ERR=%u ACTION=STOP_THEN_IDLE_RECOVERY WRITE=0\n",(unsigned)e);
            return MYY_SD_AHEAD_ERROR;
        }
        service.ahead[ahead_slot]=(st_line){ahead_base,ahead_count,true};service.cache_generation++;ahead_done++;
        if(h->async.fast){
            fast_done++;fast_bytes+=(uint64_t)ahead_count*512u;
            fast_last=now();fast_service_cycles+=fast_last-ahead_begin_cycles;
            if(fast_done==1u)fast_first=ahead_begin_cycles;
        }
    }
    unsigned us=(unsigned)((now()-start_poll)/320u);
    if(us>ahead_max_us)ahead_max_us=us;
    myy_rwdt_feed();
    return ahead_pending?MYY_SD_AHEAD_PENDING:MYY_SD_AHEAD_IDLE;
#else
    return MYY_SD_AHEAD_IDLE;
#endif
}
bool myy_sd_resident_async_defer(unsigned queued,unsigned rate){
#if PLAY_AHEAD
    if(ahead_pending&&myy_ahead_defer_ok(rate,queued,ahead_max_total_us,(unsigned)((now()-ahead_begin_cycles)/320u))){ahead_deferred++;return true;}
#else
    (void)queued;(void)rate;
#endif
    return false;
}
bool myy_sd_resident_async_drain(void){
#if PLAY_AHEAD
    /* Gracefully complete the owned read instead of cancel/reset mid-command.
     * A demand miss can join here; only one physical request is ever active. */
    while(ahead_pending){
        if(myy_sd_resident_async_poll()!=MYY_SD_AHEAD_PENDING)break;
        sd_host *h=card->bus.ctx;h->delay(h->arg,10);myy_rwdt_feed();
    }
    return !ahead_failed;
#else
    return true;
#endif
}
bool myy_sd_resident_async_can_start(void){
#if PLAY_AHEAD
    return ahead_enabled&&!ahead_pending&&!ahead_failed&&service.online&&!service.fault&&service.ahead_cache;
#else
    return false;
#endif
}
bool myy_sd_resident_async_admit(unsigned queued,unsigned rate){
#if PLAY_AHEAD
    if(!myy_sd_resident_async_can_start())return false;
    bool ok=myy_ahead_start_ok(rate,queued,ahead_max_total_us);
    if(!ok)ahead_rejected++;
    return ok;
#else
    (void)queued;(void)rate;return false;
#endif
}
#if PLAY_AHEAD
static bool ahead_submit(unsigned slot,uint64_t base,unsigned n){
    sd_host *h=card->bus.ctx;
    h->async.fast=slot>=ST_AHEAD_NORMAL_LINES;
    ahead_begin_cycles=now();ahead_last_poll_cycles=ahead_begin_cycles;ahead_req_gap_us=0;
    sd_result e=sh_async_begin(h,card,base,n,(uint32_t)(ahead_begin_cycles/320u));
    if(e){ahead_enabled=false;ahead_error++;ahead_failed=true;st_offline(&service);esp_rom_printf("MYYK SD ASYNC PLAY BEGIN=FAIL ERR=%u ACTION=STOP_THEN_IDLE_RECOVERY WRITE=0\n",(unsigned)e);return false;}
    service.ahead[slot].valid=false;
    ahead_slot=slot;ahead_base=base;ahead_count=n;ahead_pending=true;ahead_started++;service.commands++;
    if(slot==1u)ahead_next++;
    /* Start immediately rather than consume an entire producer scheduling
     * interval before A_READY. Only one request is owned, even on failure. */
    if(myy_sd_resident_async_poll()==MYY_SD_AHEAD_ERROR)return false;
    return true;
}
#endif
void myy_sd_resident_async_prefetch(uint32_t handle,const fs_entry *next,uint64_t next_offset){
#if PLAY_AHEAD
    if(!myy_sd_resident_async_can_start())return;
    unsigned slot=0,n=0;uint64_t base=0;
    if(!st_ahead_plan_file(&service,handle,&base,&n)){
        if(!next||!st_ahead_plan_entry_at(&service,next,next_offset,&base,&n))return;
        slot=1;
    }
    (void)ahead_submit(slot,base,n);
#else
    (void)handle;(void)next;(void)next_offset;
#endif
}
bool myy_sd_resident_hires_prefetch(uint32_t handle){
#if PLAY_AHEAD
    unsigned slot,n;uint64_t base;
    return myy_sd_resident_async_can_start()&&st_hires_plan(&service,handle,&slot,&base,&n)&&ahead_submit(slot,base,n);
#else
    (void)handle;return false;
#endif
}
bool myy_sd_resident_async_recover_idle(void){
#if PLAY_AHEAD
    if(!ahead_failed||ahead_pending||recovery_attempted||job!=2||!card||!reset_saved)return false;
    recovery_attempted=true;ahead_enabled=false;card_path_qualified=false;
    /* Never resume an invalidated handle. Only re-enable sync after full
     * host reset, same physical card, baseline read and same mounted volume. */
    ahead_failed=false;
    bool ok=reset_saved(card)&&card->sectors==recovery_sectors&&same((const uint8_t*)card->cid,(const uint8_t*)recovery_cid,sizeof recovery_cid)&&!sd_width4(card,sh_width)&&candidate(clock_div,blocks);
    if(ok)ok=st_mount(&service,card,card->sectors,read_blocks,cache,blocks)==FS_OK;
    uint32_t a=0,b=0;
    if(ok)ok=myy_sd_resident_identity(&a,&b)&&b==recovery_volume;
    if(ok){st_prime_attach(&service,prime_cache);}
    else{ahead_failed=true;st_offline(&service);if(poweroff)poweroff();job=3;}
    esp_rom_printf("MYYK SD ASYNC RECOVER RESULT=%s MODE=SYNC SAME_CARD=%u AUTO_PLAY=0 WRITE=0\n",ok?"PASS":"FAIL",(unsigned)ok);
    return ok;
#else
    return false;
#endif
}
void myy_sd_resident_hires_session_begin(void){
#if PLAY_AHEAD
    session_bytes0=fast_bytes;session_cycles0=fast_service_cycles;
    session_done0=fast_done;session_polls0=fast_polls;session_wall0=now();
#endif
}
void myy_sd_resident_hires_session_report(void){
#if PLAY_AHEAD
    uint64_t b=fast_bytes-session_bytes0, active=(fast_service_cycles-session_cycles0)/320u;
    uint64_t wall=(now()-session_wall0)/320u;
    unsigned n=fast_done-session_done0;
    esp_rom_printf("MYYK SD HIRES SESSION DONE=%u POLLS=%u BYTES_LO=%u BYTES_HI=%u AVG_US=%u SERVICE_BPS=%u WALL_BPS=%u WALL_US_LO=%u WALL_US_HI=%u SCOPE=SESSION_INCL_PREFILL_PAUSE_DRAIN\n",
        n,fast_polls-session_polls0,(unsigned)b,(unsigned)(b>>32),n?(unsigned)(active/n):0u,
        active?(unsigned)(b*1000000ull/active):0u,wall?(unsigned)(b*1000000ull/wall):0u,(unsigned)wall,(unsigned)(wall>>32));
#endif
}
void myy_sd_resident_async_report(void){
#if PLAY_AHEAD
    esp_rom_printf("MYYK SD ASYNC PLAY PERF ENABLED=%u STARTED=%u DONE=%u NEXT=%u DEFER=%u DEMAND_JOIN=%u HITS=%u ERR=%u MAX_POLL_US=%u MAX_TOTAL_US=%u MAX_JOIN_US=%u SLOW=%u ADMIT_REJECT=%u RECOVERY=%u SCOPE=BOOT_COUNTERS WRITE=0\n",(unsigned)ahead_enabled,ahead_started,ahead_done,ahead_next,ahead_deferred,ahead_join,service.ahead_hits,ahead_error,ahead_max_us,ahead_max_total_us,ahead_max_join_us,ahead_slow,ahead_rejected,(unsigned)recovery_attempted);
    esp_rom_printf("MYYK SD ASYNC LATENCY POLL_GAP_MAX_US=%u SLOW_GAP_MAX_US=%u LAST_SLOW_US=%u LAST_SLOW_GAP_US=%u SCOPE=OBSERVED_NOT_DEVICE_LATENCY\n",ahead_gap_max_us,ahead_slow_gap_max_us,ahead_slow_last_us,ahead_slow_last_gap_us);
    /* Divide after converting cycles to microseconds to avoid overflowing a
     * long-running byte counter. Wall span includes idle gaps between songs. */
    uint64_t active_us=fast_service_cycles/320u,span_us=fast_done?(fast_last-fast_first)/320u:0;
    unsigned active_bps=active_us?(unsigned)(fast_bytes*UINT64_C(1000000)/active_us):0;
    unsigned span_bps=span_us?(unsigned)(fast_bytes*UINT64_C(1000000)/span_us):0;
    esp_rom_printf("MYYK SD HIRES FAST PERF DONE=%u POLLS=%u BYTES_LO=%u BYTES_HI=%u AVG_US=%u SERVICE_BPS=%u SPAN_BPS=%u SCOPE=BOOT_COUNTERS BLOCKS_MAX=32\n",fast_done,fast_polls,(unsigned)fast_bytes,(unsigned)(fast_bytes>>32),fast_done?(unsigned)(active_us/fast_done):0u,active_bps,span_bps);
#endif
}
