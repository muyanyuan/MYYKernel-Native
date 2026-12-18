#include "wav_source.h"
#ifndef MYY_CROSS_FORMAT
#define MYY_CROSS_FORMAT 0
#endif
#include "flac_pcm.h"
#include "flac_md5.h"
#include "dsd_pcm.h"
#include <string.h>
#if MYY_MP3_PLAYER
#include "mp3_decoder.h"
static mp3_stream mp3;
static myy_wav_source *mp3_owner;
static uint8_t mp3_buf[MYY_MP3_MAX_FRAME_BYTES];
static const float *mp3_samples;
#endif
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "memory_runtime.h"
#if MYY_MP3_PLAYER
#include "watchdog_probe.h"
#include "mp3_fpu_gate.h"
#endif
#define FLAC_EXT EXT_RAM_BSS_ATTR
#else
#define FLAC_EXT
#endif
#if MYY_MP3_PLAYER
static FLAC_EXT uint8_t mp3_scan_window[MYY_MP3_SCAN_WINDOW];
static FLAC_EXT mp3_index mp3_offsets;
#if MYY_NORMAL_PLAYER
/* Keep a verified demand-scan prefix or full index on the same read-only
 * mount. A partial entry must not displace another complete index. */
#define MP3_PREFIX_SLOTS 2u
#define MP3_FULL_SLOT MP3_PREFIX_SLOTS
static FLAC_EXT mp3_index recent_mp3_index[MP3_PREFIX_SLOTS+1u];
typedef struct {
    st_service *owner;uint64_t token,size,valid,start,end;
    uint32_t first;unsigned rate,channels,count;bool contiguous;
} mp3_recent_meta;
/* Separate full slot and two prefixes. Prefer full on lookup. */
static mp3_recent_meta recent_mp3[MP3_PREFIX_SLOTS+1u];
static const fs_file *mp3_live_file(const myy_wav_source *s){
    if(!s||!s->service||!s->service->online||s->service->fault||!s->service->mount_token)return 0;
    const st_slot *slot=&s->service->slot[s->handle&3u];
    return slot->live&&slot->gen==(s->handle>>2)?&slot->file:0;
}
static bool mp3_recent_matches(const mp3_recent_meta *r,const myy_wav_source *s,const fs_file *f){
    return r->owner==s->service&&r->token==s->service->mount_token&&
           r->first==f->first&&r->size==f->size&&r->valid==f->valid&&
           r->contiguous==f->contiguous&&r->start==mp3.start&&
           r->rate==mp3.rate&&r->channels==mp3.channels&&r->end<=mp3.end;
}
static void mp3_remember_index(const myy_wav_source *s){
    const fs_file *f=mp3_live_file(s);
    if(!f||!s->mp3_fast||!mp3_offsets.count||
       mp3_offsets.pos<=mp3.start||mp3_offsets.pos>mp3.end||
       mp3_offsets.used!=(mp3_offsets.count-1u)/MYY_MP3_INDEX_STRIDE+1u||
       mp3_offsets.used>MYY_MP3_INDEX_CAP||mp3.end>f->valid)return;
    /* A fully walked, sequential prefix at physical EOF is also a valid
     * complete header index, even if the background indexer never ran. */
    bool complete=mp3_offsets.pos==mp3.end&&!s->mp3_estimated&&
                  s->info.frames==(uint64_t)mp3_offsets.count*1152u;
    if(s->mp3_indexed){
        if(mp3_offsets.count!=mp3.count||!complete)return;
    }else if(!complete){
        /* Ordinary decode and resident-cache scans extend the verified
         * sequential prefix. Never save the 16-header open probe alone. */
        if(mp3_offsets.count<MYY_MP3_INDEX_STRIDE||mp3_offsets.pos==mp3.end)return;
        if(mp3_recent_matches(&recent_mp3[MP3_FULL_SLOT],s,f))return;
    }
    unsigned slot=MP3_FULL_SLOT;
    if(!complete){
        unsigned weakest=0,empty=MP3_PREFIX_SLOTS;
        for(unsigned i=0;i<MP3_PREFIX_SLOTS;i++){
            const mp3_recent_meta *r=&recent_mp3[i];
            if(mp3_recent_matches(r,s,f)){
                if(r->count>=mp3_offsets.count)return;
                slot=i;break;
            }
            if(r->owner!=s->service||r->token!=s->service->mount_token)empty=i;
            if(r->count<recent_mp3[weakest].count)weakest=i;
        }
        if(slot==MP3_FULL_SLOT){
            slot=empty<MP3_PREFIX_SLOTS?empty:weakest;
            if(empty==MP3_PREFIX_SLOTS&&!s->mp3_index_headers&&
               recent_mp3[slot].count>=mp3_offsets.count)return;
        }
    }
    mp3_index *idx=&recent_mp3_index[slot];mp3_recent_meta *r=&recent_mp3[slot];
    idx->used=mp3_offsets.used;idx->count=mp3_offsets.count;idx->pos=mp3_offsets.pos;
    memcpy(idx->offsets,mp3_offsets.offsets,mp3_offsets.used*sizeof(uint32_t));
    *r=(mp3_recent_meta){.owner=s->service,.token=s->service->mount_token,
        .first=f->first,.size=f->size,.valid=f->valid,.contiguous=f->contiguous,
        .start=mp3.start,.end=mp3.end,.rate=mp3.rate,.channels=mp3.channels,.count=mp3_offsets.count};
#ifdef ESP_PLATFORM
    esp_rom_printf("MYYK MP3 INDEX SAVE KIND=%s HEADERS=%u DEMAND=%u CACHE=%u SLOT=%u SCOPE=MOUNT_RAM\n",complete?"FULL":"PREFIX",idx->count,s->mp3_index_headers,s->mp3_cache_headers,slot);
#endif
}
static bool mp3_restore_index(myy_wav_source *s){
    const fs_file *f=mp3_live_file(s);
    if(!f)return false;
    for(int slot=MP3_FULL_SLOT;slot>=0;slot--){
        const mp3_recent_meta *r=&recent_mp3[slot];const mp3_index *idx=&recent_mp3_index[slot];
        if(!mp3_recent_matches(r,s,f)||idx->pos<mp3_offsets.pos||
           r->count<mp3_offsets.count||!idx->used)continue;
        mp3_offsets.used=idx->used;mp3_offsets.count=idx->count;mp3_offsets.pos=idx->pos;
        memcpy(mp3_offsets.offsets,idx->offsets,mp3_offsets.used*sizeof(uint32_t));
        s->mp3_index_reused=true;
        if(slot==MP3_FULL_SLOT){
            mp3.count=r->count;mp3.end=r->end;s->mp3_indexed=true;s->mp3_estimated=false;
            s->info.frames=(uint64_t)mp3.count*1152u;s->info.bytes=s->info.frames*s->info.align;
        }
        return true;
    }
    return false;
}
#endif
#if MYY_MP3_NEXT_PRIME
static FLAC_EXT uint8_t next_mp3_bytes[MYY_MP3_MAX_FRAME_BYTES];
static st_service *next_service;
static uint32_t next_first;
static uint64_t next_size,next_valid;
static bool next_contiguous,next_ready,next_finished,next_id3_known,next_need_valid;
static uint64_t next_off,next_need,next_start;
static unsigned next_count,next_bytes;
#if MYY_MP3_CONTINUOUS && MYY_MP3_GAPLESS_TRIM
static uint32_t next_epoch;
#endif
static mp3_header next_header;
#endif
#endif
static flac_decoder decoder;
static FLAC_EXT uint8_t flac_seek_window[16384u];
static FLAC_EXT int32_t frame_samples[2][FLAC_BLOCK_MAX];
/* Wide side scratch belongs exclusively to the live primary decoder. No
 * speculative decoder may borrow it. 128 KiB PSRAM; no extra SRAM PCM pool. */
static FLAC_EXT int64_t wide_side_samples[FLAC_BLOCK_MAX];
static bool wide_source_authorized;
#ifndef ESP_PLATFORM
static bool wide_decoder_qualified,wide_source_verified;
#endif
#ifndef MYY_FLAC_FAST_SRAM
#define MYY_FLAC_FAST_SRAM 1
#endif
#if MYY_FLAC_FAST_SRAM
#define FLAC_FAST_BLOCK 1024u
static int32_t fast_samples[2][FLAC_FAST_BLOCK];
#endif
static flac_md5 stream_md5;
#if defined(ESP_PLATFORM) && MYY_NORMAL_PLAYER
#include <stdatomic.h>
#include "idle_runtime.h"
/* Core0 publishes immutable slots. Core1 normally consumes; Core0 can
 * help when Core1 is rendering. A try-lock serializes all hash consumers,
 * so no context or slot can be touched concurrently. No lock in an ISR. */
#define HASH_SLOTS 8u
static uint8_t hash_queue[HASH_SLOTS][2048];
static unsigned hash_len[HASH_SLOTS];
static atomic_uint hash_head,hash_tail,hash_online,hash_failed,hash_lock;
static unsigned hash_submitted,hash_fallback,hash_helped,hash_recovered;
static bool hash_claim(void){
    unsigned expected=0;
    return atomic_compare_exchange_strong_explicit(&hash_lock,&expected,1u,memory_order_acquire,memory_order_relaxed);
}
static void hash_release(void){atomic_store_explicit(&hash_lock,0u,memory_order_release);}
static bool hash_consume_one(bool help){
    if(!hash_claim())return false;
    unsigned t=atomic_load_explicit(&hash_tail,memory_order_relaxed);
    unsigned h=atomic_load_explicit(&hash_head,memory_order_acquire);
    bool did=t!=h&&!atomic_load_explicit(&hash_failed,memory_order_acquire);
    if(did){
        flac_md5_update(&stream_md5,hash_queue[t%HASH_SLOTS],hash_len[t%HASH_SLOTS]);
        atomic_store_explicit(&hash_tail,t+1u,memory_order_release);
        if(help)hash_helped++;
    }
    hash_release();return did;
}
void myy_wav_hash_worker(void){
    atomic_store_explicit(&hash_online,1,memory_order_release);
    if(atomic_load_explicit(&hash_failed,memory_order_acquire))return;
    if(atomic_load_explicit(&hash_head,memory_order_acquire)!=atomic_load_explicit(&hash_tail,memory_order_acquire))
        (void)hash_consume_one(false);
}
bool myy_wav_hash_pending(void){return !atomic_load_explicit(&hash_failed,memory_order_acquire)&&atomic_load_explicit(&hash_head,memory_order_acquire)!=atomic_load_explicit(&hash_tail,memory_order_acquire);}
/* Wait only for ownership progress. A renderer that has not acquired
 * the hash lock cannot block Core0. A genuinely stalled owner still
 * fails closed; no context is reset until that owner releases the lock. */
static bool hash_wait(bool room){
    uint32_t start;__asm__ volatile("rdcycle %0":"=r"(start));
    while(myy_wav_hash_pending()){
        unsigned h=atomic_load_explicit(&hash_head,memory_order_relaxed);
        unsigned t=atomic_load_explicit(&hash_tail,memory_order_acquire);
        if(room&&h-t<HASH_SLOTS)return true;
        if(hash_consume_one(true)){__asm__ volatile("rdcycle %0":"=r"(start));continue;}
        uint32_t now;__asm__ volatile("rdcycle %0":"=r"(now));
        if((uint32_t)(now-start)>=640000u){
            if(!myy_wav_hash_pending())break;
            atomic_store_explicit(&hash_failed,1,memory_order_release);return false;
        }
        myy_s31_idle_kick_render();esp_rom_delay_us(5);
    }
    return !atomic_load_explicit(&hash_failed,memory_order_acquire);
}
static bool hash_drain(void){return hash_wait(false);}
/* Only called before opening a NEW decoder. Never salvage a failed MD5
 * as valid; discard old slots only when no old consumer owns the context. */
static bool hash_prepare(void){
    if(!atomic_load_explicit(&hash_failed,memory_order_acquire))return hash_drain();
    if(!hash_claim())return false;
    unsigned h=atomic_load_explicit(&hash_head,memory_order_acquire);
    atomic_store_explicit(&hash_tail,h,memory_order_release);
    atomic_store_explicit(&hash_failed,0,memory_order_release);
    hash_recovered++;hash_release();return true;
}
static bool hash_submit(const uint8_t *p,unsigned n,bool async){
    if(atomic_load_explicit(&hash_failed,memory_order_acquire))return false;
    if(async&&n<=2048u&&atomic_load_explicit(&hash_online,memory_order_acquire)){
        unsigned h=atomic_load_explicit(&hash_head,memory_order_relaxed);
        unsigned t=atomic_load_explicit(&hash_tail,memory_order_acquire);
        if(h-t>=HASH_SLOTS&&!hash_wait(true))return false;
        memcpy(hash_queue[h%HASH_SLOTS],p,n);hash_len[h%HASH_SLOTS]=n;
        atomic_store_explicit(&hash_head,h+1u,memory_order_release);
        hash_submitted++;myy_s31_idle_kick_render();return true;
    }
    if(!hash_drain())return false;
    /* Empty queue, single producer; no consumer can update the context. */
    flac_md5_update(&stream_md5,p,n);hash_fallback++;return true;
}

#else
static bool hash_drain(void){return true;}
static bool hash_prepare(void){return true;}
static bool hash_submit(const uint8_t *p,unsigned n,bool async){(void)async;flac_md5_update(&stream_md5,p,n);return true;}
#endif

static uint32_t frame_cycles(void){
#ifdef ESP_PLATFORM
    uint32_t t;__asm__ volatile("rdcycle %0":"=r"(t));return t;
#else
    return 0;
#endif
}
/* One explicit playback source at a time. */
static myy_wav_source *flac_owner;
#ifdef ESP_PLATFORM
static mya_handle live_wide_lease;
static int32_t *live_wide_planes;
static bool live_wide_side_sram;
static void live_wide_release(void){
    if(!live_wide_planes)return;
    decoder.sample[0]=frame_samples[0];decoder.sample[1]=frame_samples[1];decoder.wide_side=wide_side_samples;
    live_wide_side_sram=false;
    bool ok=myy_mem_put(MYY_RAM_INTERNAL,live_wide_lease);
    live_wide_planes=0;
    esp_rom_printf("MYYK FLAC32 LIVE SRAM RELEASE=%u\n",(unsigned)ok);
}
#endif
#ifndef ESP_PLATFORM
/* Boot-only, before any live source owns the shared decoder. */
bool myy_wav_flac32_qualify(void){
    if(flac_owner)return false;
    wide_source_authorized=wide_source_verified=false;
    bool ok=wide_decoder_qualified=flac_wide_selftest(&decoder);
    /* Clear stale fixture pointers without a second decoder on the stack. */
    for(unsigned i=0;i<sizeof(decoder);i++)((uint8_t *)&decoder)[i]=0;
    return ok;
}
#endif
static fs_dir root;
static fs_entry entry;
static bool match(const char *s,const char *n){for(unsigned i=0;;i++){char c=s[i];if(c>='a'&&c<='z')c=(char)(c-'a'+'A');if(c!=n[i])return false;if(!c)return true;}}
static FLAC_EXT st_window file_window;
static bool read_at(void *p,uint64_t off,uint8_t *buf,unsigned n){
    myy_wav_source *s=p;return s->live&&st_window_read(s->service,s->handle,&file_window,off,buf,n);
}
/* A refill can straddle the previous file window and a newly published
 * physical cache line. Consume the verified prefix, then request only
 * the missing suffix without mutating the live cursor or doing SD I/O.
 * The caller publishes nothing unless the entire request succeeds. */
static bool cache_read_split(myy_wav_source *s,uint64_t off,uint8_t *buf,unsigned n){
    if(!s||!s->live||!s->service||!s->service->online||s->service->fault)return false;
    const st_slot *slot=&s->service->slot[s->handle&3u];
    if(!slot->live||slot->gen!=(s->handle>>2))return false;
    if(file_window.owner==s->service&&file_window.handle==s->handle&&off>=file_window.off&&off-file_window.off<file_window.count){
        unsigned skip=(unsigned)(off-file_window.off),take=file_window.count-skip;
        if(take>n)take=n;
        memcpy(buf,file_window.data+skip,take);
        off+=take;buf+=take;n-=take;
        if(!n)return true;
    }
    return st_read_cached_at(s->service,s->handle,off,buf,n);
}
/* Sequential cache-only refills follow the end of the private input window. */
/* Preserve narrow parser and normal fast-path behavior. Only a qualified
 * explicitly wide STREAMINFO may use the wider parser. */
static wav_result source_flac_open(myy_wav_source *s,uint64_t size){
    wav_result e=flac_open(&decoder,read_at,s,size,frame_samples,&s->info);
    if(e==WAV_UNSUPPORTED&&wide_source_authorized){
        e=flac_open_wide(&decoder,read_at,s,size,frame_samples[0],frame_samples[1],wide_side_samples,FLAC_BLOCK_MAX,&s->info);
        if(!e&&s->info.bits!=32u)e=WAV_UNSUPPORTED;
#ifdef ESP_PLATFORM
        if(!e&&decoder.max_block<=4096u){
            void *p=0;
            if(!live_wide_planes){
                /* Lease the whole otherwise-idle 64 KiB arena: two 4096
                 * int32 planes + one 4096 int64 side plane. The original
                 * 32 KiB lease remains a safe fallback. */
                live_wide_side_sram=myy_mem_take(MYY_RAM_INTERNAL,MYA_AUDIO,65536u,64u,&live_wide_lease,&p);
                if(live_wide_side_sram||myy_mem_take(MYY_RAM_INTERNAL,MYA_AUDIO,32768u,64u,&live_wide_lease,&p))live_wide_planes=p;
            }
            if(live_wide_planes){
                decoder.sample[0]=live_wide_planes;decoder.sample[1]=live_wide_planes+4096;
                if(live_wide_side_sram)decoder.wide_side=(int64_t *)(void *)(live_wide_planes+8192);
            }
            esp_rom_printf("MYYK FLAC32 LIVE SRAM ACTIVE=%u SIDE=%u BLOCK=%u\n",(unsigned)(live_wide_planes!=0),(unsigned)live_wide_side_sram,decoder.max_block);
        }
#endif
    }
    return e;
}
static bool hires_flac_read(void *p,uint64_t off,uint8_t *buf,unsigned n){
    myy_wav_source *s=p;
    return s&&s->live&&s->hires_cache_only&&flac_owner==s&&off==decoder.pos&&
        st_hires_read(s->service,s->handle,buf,n);
}
bool myy_wav_hires_flac_supported(const myy_wav_source *s){
    return s&&s->live&&s->flac&&flac_owner==s&&(s->info.bits!=32u||(wide_source_authorized&&s->info.rate==384000u&&decoder.max_block<=4096u))&&s->info.rate>=88200u&&
        decoder.min_block==decoder.max_block&&
        decoder.max_block>=256u&&decoder.max_block<=MYY_HIRES_FLAC_BLOCK_MAX&&
        decoder.max_frame_bytes>0u&&decoder.max_frame_bytes<=MYY_HIRES_FLAC_FRAME_MAX;
}
bool myy_wav_hires_begin(myy_wav_source *s){
    if(!s||!s->live||s->mp3||!st_hires_supported(s->service,s->handle))return false;
    if(s->flac){
        if(!myy_wav_hires_flac_supported(s)||st_seek(s->service,s->handle,decoder.pos))return false;
        decoder.frame_limit=decoder.max_frame_bytes;decoder.read=hires_flac_read;
    }
    s->hires_cache_only=true;return true;
}
bool myy_wav_hires_ready(const myy_wav_source *s,unsigned frames){
    if(!s||!s->hires_cache_only||!frames||frames>256u)return false;
    if(!s->flac)return st_hires_ready(s->service,s->handle,frames*s->info.align);
    if(flac_owner!=s||!decoder.frame_limit||decoder.bad||s->frame_pos>s->frame_count||
        decoder.pos>decoder.size||decoder.used>decoder.avail||s->flac_tail_pos>s->flac_tail_count)return false;
    if(s->flac_wide_pending)return false;
    if(s->frame_count-s->frame_pos+s->flac_tail_count-s->flac_tail_pos>=frames)return true;
    /* At most one new frame per 256 samples; include whole refill windows. */
    unsigned buffered=decoder.avail-decoder.used;
    unsigned need=decoder.frame_limit>buffered?decoder.frame_limit-buffered:0u;
    need=((need+FLAC_INPUT_BYTES-1u)/FLAC_INPUT_BYTES)*FLAC_INPUT_BYTES;
    if(need>decoder.size-decoder.pos)need=(unsigned)(decoder.size-decoder.pos);
    return !need||st_hires_ready(s->service,s->handle,need);
}
/* Single owner and existing planes only. Publishing a decoded frame here
 * never advances the PCM cursor, MD5 or the DMA queue. */
static void flac_diag(myy_wav_source *s);
static bool early_take(myy_wav_source *s);
static void early_cancel(myy_wav_source *s);
static bool early_finish_demand(myy_wav_source *s);
static wav_result flac_decode_next(myy_wav_source *s){
    if(early_take(s)||early_finish_demand(s))return WAV_OK;
    early_cancel(s);
    unsigned count=0;uint32_t start=frame_cycles();
    wav_result e=flac_frame(&decoder,&count);
    uint32_t elapsed=frame_cycles()-start;
    s->flac_total_cycles+=elapsed;if(elapsed>s->flac_max_cycles)s->flac_max_cycles=elapsed;
    flac_diag(s);if(e)return e;
    if(!count)return WAV_FORMAT;
    s->frame_count=count;s->frame_pos=0;s->flac_blocks++;
    return WAV_OK;
}
wav_result myy_wav_hires_prime(myy_wav_source *s,bool *primed){
    if(!primed)return WAV_RANGE;
    *primed=false;
    if(!s||!s->live||!s->hires_cache_only||!s->flac||flac_owner!=s)return WAV_RANGE;
    if(s->frames>s->info.frames||s->frame_pos>s->frame_count)return WAV_FORMAT;
    if(s->flac_wide_pending)return WAV_OK;
    if(decoder.bad)return decoder.io?WAV_IO:WAV_FORMAT;
    if(s->frames==s->info.frames||s->frame_pos!=s->frame_count)return WAV_OK;
    if(!myy_wav_hires_ready(s,1u))return WAV_OK; /* cache miss: do not touch decoder */
    wav_result e=flac_decode_next(s);
    if(!e){s->flac_primed_blocks++;*primed=true;}
    return e;
}
/* The planes are exhausted before speculation, so rollback need only restore
 * the decoder descriptor, not the old samples. No SD demand or PCM/MD5 updates. */
static FLAC_EXT flac_decoder prime_checkpoint;
static flac_slice seek_slice;
static uint32_t seek_slice_cycles,seek_last_cycles;
/* Only a fully consumed plane may be overwritten by a preroll transaction.
 * Cancel restores the old descriptor; the old samples are no longer needed. */
static void seek_slice_cancel(myy_wav_source *s){
    if(s&&s->flac_slice_pending&&flac_owner==s){decoder=prime_checkpoint;s->flac_slice_pending=false;seek_slice.stage=0;}
}
/* Only the unconsumed suffix shorter than a DMA block; no second frame pool. */
static FLAC_EXT int32_t prime_tail[2][256];
/* Wide live frame is decoded cooperatively in the existing SRAM planes.
 * Retain the sub-block suffix and descriptor until CRC/stereo commit.
 * No producer cursor, hash or DMA publication during a partial decode. */
static flac_slice wide_live_slice;
static uint32_t wide_live_cycles;
static void wide_live_abort(myy_wav_source *s){
    if(!s||!s->flac_wide_pending||flac_owner!=s)return;
    decoder=prime_checkpoint;
    unsigned tail=s->frame_count-s->frame_pos;
    for(unsigned c=0;c<2;c++)for(unsigned j=0;j<tail;j++)
        decoder.sample[c][s->frame_pos+j]=prime_tail[c][j];
    s->flac_wide_pending=false;wide_live_slice=(flac_slice){0};
}
wav_result myy_wav_hires_wide_step(myy_wav_source *s,unsigned frames,bool *ready){
    if(!ready)return WAV_RANGE;
    *ready=false;
    if(!s||!s->live||!s->hires_cache_only||!s->flac||s->info.bits!=32u||
       flac_owner!=s||!frames||frames>256u||s->frame_pos>s->frame_count||
       s->flac_tail_pos>s->flac_tail_count||s->frames>s->info.frames||
       frames>s->info.frames-s->frames)return WAV_RANGE;
    if(!s->flac_wide_pending){
        unsigned tail=s->frame_count-s->frame_pos;
        if(tail+s->flac_tail_count-s->flac_tail_pos>=frames){*ready=true;return WAV_OK;}
        if(s->flac_tail_pos!=s->flac_tail_count||tail>=256u)return WAV_FORMAT;
        if(!myy_wav_hires_ready(s,frames))return WAV_OK;
        prime_checkpoint=decoder;
        for(unsigned c=0;c<2;c++)for(unsigned j=0;j<tail;j++)
            prime_tail[c][j]=decoder.sample[c][s->frame_pos+j];
        wide_live_slice=(flac_slice){0};wide_live_cycles=0;s->flac_wide_pending=true;
    }
    unsigned n=0;bool done=false;uint32_t at=frame_cycles();
    wav_result e=flac_frame_step(&decoder,&wide_live_slice,1024u,&n,&done);
    uint32_t dt=frame_cycles()-at;wide_live_cycles+=dt;s->flac_wide_steps++;
    if(dt>s->flac_wide_max_cycles)s->flac_wide_max_cycles=dt;
    if(e||(done&&!n)){flac_diag(s);wide_live_abort(s);return e?e:WAV_FORMAT;}
    if(!done)return WAV_OK;
    s->flac_tail_count=s->frame_count-s->frame_pos;s->flac_tail_pos=0;
    s->frame_count=n;s->frame_pos=0;s->flac_wide_pending=false;
    s->flac_blocks++;s->flac_primed_blocks++;
    s->flac_total_cycles+=wide_live_cycles;
    if(wide_live_cycles>s->flac_max_cycles)s->flac_max_cycles=wide_live_cycles;
    flac_diag(s);
    *ready=s->frame_count+s->flac_tail_count>=frames;
    return *ready?WAV_OK:WAV_FORMAT;
}
static void flac_player_policy(myy_wav_source *s){
#if MYY_NORMAL_PLAYER
    decoder.retain_verified_tail=s->info.rate<=48000u;
#else
    (void)s;
#endif
}
static void flac_diag(myy_wav_source *s){
    s->flac_error_stage=decoder.error_stage;
    s->flac_error_at=decoder.pos-(decoder.avail-decoder.used);
    s->flac_trailing_bytes=decoder.trailing_bytes;
}
static unsigned prime_refills;
static bool legacy_prime_read(void *ctx,uint64_t off,uint8_t *out,unsigned n){
    myy_wav_source *s=ctx;
    if(!s||!s->live||++prime_refills>8u)return false;
    return cache_read_split(s,off,out,n);
}
/* Independent decoder and alternate planes. Never overwrite live PCM, even
 * if a speculative read fails. Only normal low-rate PSRAM sources qualify.
 * Small SRAM frames keep the old fast path; high-rate path is unchanged. */
#define EARLY_BLOCK_MAX 4608u
#include "ahead_policy.h"
static FLAC_EXT int32_t early_samples[2][EARLY_BLOCK_MAX];
/* Keep the hot bitreader and CRC table in SRAM; sample planes stay in PSRAM. */
static flac_decoder early_decoder;
static flac_slice early_slice;
static unsigned early_refills,early_missing_bytes;
static uint64_t early_missing_off;
static uint32_t early_cycles;
static bool early_read(void *ctx,uint64_t off,uint8_t *out,unsigned n){
    myy_wav_source *s=ctx;
    if(!s||!s->live||++early_refills>8u){early_missing_bytes=0;return false;}
    if(cache_read_split(s,off,out,n))return true;
    early_missing_off=off;early_missing_bytes=n;return false;
}
bool myy_wav_early_prime_ready(const myy_wav_source *s){
    return s&&s->live&&s->flac&&flac_owner==s&&s->info.bits!=32u&&!s->flac_fast&&!s->hires_cache_only&&
        !s->flac_slice_pending&&!s->flac_prime_pending&&!decoder.bad&&!s->flac_early_count&&
        s->flac_early_max_cycles<=2560000u&& /* stop speculative slices after >8ms observed */
        s->info.rate<=48000u&&decoder.max_block>=1152u&&decoder.max_block<=EARLY_BLOCK_MAX&&
        decoder.max_frame_bytes&&decoder.max_frame_bytes<=32768u&&decoder.decoded<s->info.frames&&
        s->flac_tail_pos==s->flac_tail_count&&s->frame_pos<=s->frame_count&&
        s->frame_count-s->frame_pos>=256u&&
        (s->flac_early_pending||!s->flac_early_tried||s->flac_early_last!=decoder.decoded||
         (s->info.bits==24u&&s->flac_early_retry_pending&&s->service&&
          s->flac_early_retry_gen!=s->service->cache_generation&&s->frame_count-s->frame_pos>=1024u));
}
static void early_cancel(myy_wav_source *s){
    if(!s||flac_owner!=s)return;
    if(s->flac_early_pending||s->flac_early_count)s->flac_early_drops++;
    s->flac_early_pending=false;s->flac_early_count=0;s->flac_early_retry_pending=false;s->flac_early_short_slices=0;early_slice.stage=0;
}
bool myy_wav_early_prime_step(myy_wav_source *s){
    if(!myy_wav_early_prime_ready(s))return false;
    uint32_t start=frame_cycles();
    if(!s->flac_early_pending){
        bool retry=s->flac_early_tried&&s->flac_early_last==decoder.decoded;
        if(retry){
            /* A generation change alone is not proof that the missing
             * window arrived. Abandoned decoder input is safe scratch. */
            s->flac_early_retry_gen=s->service->cache_generation;
            if(!early_missing_bytes||early_missing_bytes>sizeof early_decoder.input||
               !cache_read_split(s,early_missing_off,early_decoder.input,early_missing_bytes))return false;
            s->flac_early_retries++;s->flac_early_retry_pending=false;
        }
        else s->flac_early_retry_pending=s->info.bits==24u;
        s->flac_early_tried=true;s->flac_early_last=decoder.decoded;s->flac_early_attempts++;
        early_decoder=decoder;early_decoder.read=early_read;
        bool alternate=decoder.sample[0]==frame_samples[0];
        early_decoder.sample[0]=alternate?early_samples[0]:frame_samples[0];
        early_decoder.sample[1]=alternate?early_samples[1]:frame_samples[1];
        early_refills=0;early_missing_bytes=0;early_cycles=0;early_slice=(flac_slice){0};s->flac_early_pending=true;
    }
    unsigned n=0;bool done=false;
    unsigned budget=myy_early_recover_budget(s->info.bits,s->flac_early_max_cycles,s->flac_early_short_slices);
    wav_result e=flac_frame_step(&early_decoder,&early_slice,budget,&n,&done);
    uint32_t dt=frame_cycles()-start;early_cycles+=dt;s->flac_early_steps++;
    if(dt>s->flac_early_max_cycles)s->flac_early_max_cycles=dt;
    s->flac_early_short_slices=myy_early_recover_count(s->flac_early_short_slices,budget,dt);
    if(e||(done&&!n)){
        s->flac_early_short_slices=0;
        if(early_decoder.io){s->flac_early_misses++;if(!early_missing_bytes)s->flac_early_retry_pending=false;if(s->service)s->flac_early_retry_gen=s->service->cache_generation;}
        else {s->flac_early_errors++;s->flac_early_retry_pending=false;}
        s->flac_early_pending=false;early_slice.stage=0;return true;
    }
    if(done){s->flac_early_pending=false;s->flac_early_retry_pending=false;s->flac_early_count=n;s->flac_early_hits++;}
    return true; /* did bounded work, not necessarily a verified frame */
}
static bool early_publish(myy_wav_source *s,bool demand){
    if(!s->flac_early_count||flac_owner!=s||s->frame_pos!=s->frame_count||s->flac_tail_pos!=s->flac_tail_count)return false;
    /* The active descriptor has not advanced since staging began. Swap
     * planes without copying samples; MD5 and PCM cursor stay with consumer. */
    if(early_decoder.decoded!=decoder.decoded+s->flac_early_count){early_cancel(s);return false;}
    decoder=early_decoder;decoder.read=read_at;
    s->frame_count=s->flac_early_count;s->frame_pos=0;s->flac_early_count=0;
    s->flac_blocks++;
    if(demand)s->flac_early_demand++;
    else {s->flac_primed_blocks++;s->flac_prime_attempts++;s->flac_prime_cycles+=early_cycles;if(early_cycles>s->flac_prime_max_cycles)s->flac_prime_max_cycles=early_cycles;}
    s->flac_total_cycles+=early_cycles;
    if(early_cycles>s->flac_max_cycles)s->flac_max_cycles=early_cycles;
    flac_diag(s);return true;
}
static bool early_take(myy_wav_source *s){return early_publish(s,false);}
/* Demand can finish a still-valid partial private-bank decode rather than
 * discarding already reconstructed samples. No publication before CRC and
 * exact decoded-count checks; the original live descriptor remains intact
 * on failure, so the ordinary synchronous decoder is the authority. */
static bool early_finish_demand(myy_wav_source *s){
    if(!s->flac_early_pending||flac_owner!=s||s->frame_pos!=s->frame_count||
       s->flac_tail_pos!=s->flac_tail_count||early_decoder.bad||
       early_decoder.decoded!=decoder.decoded)return false;
    early_decoder.read=decoder.read;
    unsigned n=0;bool done=false;wav_result e=WAV_OK;uint32_t start=frame_cycles();
    for(unsigned i=0;i<32u&&!e&&!done;i++)e=flac_frame_step(&early_decoder,&early_slice,4096u,&n,&done);
    early_cycles+=frame_cycles()-start;
    if(e||!done||!n){early_cancel(s);return false;}
    s->flac_early_pending=false;s->flac_early_retry_pending=false;s->flac_early_count=n;
    return early_publish(s,true);
}
/* A transaction can outlive one root poll. The only old samples that may
 * be overwritten are copied into prime_tail; no PCM cursor or MD5 is changed.
 * Demand resumes the very same decoder using the ordinary reader, rather
 * than starting from scratch. A cache miss or speculative CRC failure rolls
 * back to the exact original descriptor and restores the saved suffix. */
static flac_slice prime_slice;
static uint32_t prime_slice_cycles;
static void prime_account(myy_wav_source *s){
    s->flac_prime_cycles+=prime_slice_cycles;
    if(prime_slice_cycles>s->flac_prime_max_cycles)s->flac_prime_max_cycles=prime_slice_cycles;
}
static void prime_abort(myy_wav_source *s){
    if(!s||!s->flac_prime_pending||flac_owner!=s)return;
    decoder=prime_checkpoint;
    unsigned tail=s->frame_count-s->frame_pos;
    for(unsigned c=0;c<2;c++)for(unsigned i=0;i<tail;i++)decoder.sample[c][s->frame_pos+i]=prime_tail[c][i];
    s->flac_prime_pending=false;prime_slice.stage=0;
    prime_account(s);
}
static void prime_cancel(myy_wav_source *s){
    if(s&&s->flac_prime_pending&&flac_owner==s){s->flac_prime_cancelled++;prime_abort(s);}
}
static void prime_publish(myy_wav_source *s,unsigned n,bool demand){
    unsigned tail=s->frame_count-s->frame_pos;
    decoder.read=prime_checkpoint.read;s->flac_prime_pending=false;
    s->flac_tail_pos=0;s->flac_tail_count=tail;flac_diag(s);
    s->frame_count=n;s->frame_pos=0;s->flac_blocks++;
    if(demand)s->flac_prime_demand++;else s->flac_primed_blocks++;
    prime_account(s);s->flac_total_cycles+=prime_slice_cycles;
    if(prime_slice_cycles>s->flac_max_cycles)s->flac_max_cycles=prime_slice_cycles;
}
static bool legacy_prime_step(myy_wav_source *s,unsigned budget){
    if(!s||!s->live||!s->flac||s->hires_cache_only||s->flac_slice_pending||flac_owner!=s||decoder.bad||
       !myy_wav_legacy_prime_ready(s)||s->flac_early_count||s->flac_early_pending)return false;
    if(!s->flac_prime_pending){
        if(decoder.decoded>=s->info.frames||(s->flac_prime_tried&&s->flac_prime_last_frame==decoder.decoded))return false;
        s->flac_prime_tried=true;s->flac_prime_last_frame=decoder.decoded;
        if(s->info.rate>48000u||decoder.max_block>4608u||!decoder.max_frame_bytes||decoder.max_frame_bytes>32768u){s->flac_prime_unsupported++;return false;}
        unsigned tail=s->frame_count-s->frame_pos;
        for(unsigned c=0;c<2;c++)for(unsigned i=0;i<tail;i++)prime_tail[c][i]=decoder.sample[c][s->frame_pos+i];
        s->flac_prime_attempts++;prime_checkpoint=decoder;prime_refills=0;
        decoder.read=legacy_prime_read;prime_slice=(flac_slice){0};prime_slice_cycles=0;s->flac_prime_pending=true;
    }
    unsigned n=0;bool done=false;uint32_t start=frame_cycles();
    wav_result e=flac_frame_step(&decoder,&prime_slice,budget,&n,&done);
    uint32_t dt=frame_cycles()-start;prime_slice_cycles+=dt;s->flac_prime_slices++;
    if(dt>s->flac_prime_slice_max_cycles)s->flac_prime_slice_max_cycles=dt;
    if(e||(done&&!n)){if(decoder.io)s->flac_prime_cache_miss++;else s->flac_prime_rollback++;prime_abort(s);return false;}
    if(!done)return false;
    prime_publish(s,n,false);return true;
}
bool myy_wav_legacy_prime_step(myy_wav_source *s){return legacy_prime_step(s,1024u);}
/* Runtime fast path: the legacy <256-sample tail admits only a short
 * pre-demand window. Complete one cache-only frame under the existing
 * PCM reserve/time guard. Keep the resumable API for experiments, not
 * the normal playback producer until an earlier staging window exists. */
bool myy_wav_legacy_prime(myy_wav_source *s){
    if(!s||!s->live||!s->flac||s->hires_cache_only||s->flac_slice_pending||s->flac_prime_pending||flac_owner!=s||decoder.bad||
       !myy_wav_legacy_prime_ready(s)||s->flac_early_count||s->flac_early_pending||decoder.decoded>=s->info.frames)return false;
    early_cancel(s);
    if(s->flac_prime_tried&&s->flac_prime_last_frame==decoder.decoded)return false;
    s->flac_prime_tried=true;s->flac_prime_last_frame=decoder.decoded;
    if(s->info.rate>48000u||decoder.max_block>4608u||!decoder.max_frame_bytes||decoder.max_frame_bytes>32768u){s->flac_prime_unsupported++;return false;}
    unsigned tail=s->frame_count-s->frame_pos;
    for(unsigned c=0;c<2;c++)for(unsigned i=0;i<tail;i++)prime_tail[c][i]=decoder.sample[c][s->frame_pos+i];
    s->flac_prime_attempts++;prime_checkpoint=decoder;prime_refills=0;
    decoder.read=legacy_prime_read;
    unsigned n=0;uint32_t start=frame_cycles();wav_result e=flac_frame(&decoder,&n);uint32_t dt=frame_cycles()-start;
    s->flac_prime_cycles+=dt;if(dt>s->flac_prime_max_cycles)s->flac_prime_max_cycles=dt;
    if(e||!n){if(decoder.io)s->flac_prime_cache_miss++;else s->flac_prime_rollback++;decoder=prime_checkpoint;
        for(unsigned c=0;c<2;c++)for(unsigned i=0;i<tail;i++)decoder.sample[c][s->frame_pos+i]=prime_tail[c][i];
        return false;
    }
    s->flac_tail_pos=0;s->flac_tail_count=tail;flac_diag(s);
    decoder.read=prime_checkpoint.read;s->frame_count=n;s->frame_pos=0;s->flac_blocks++;s->flac_primed_blocks++;
    s->flac_total_cycles+=dt;if(dt>s->flac_max_cycles)s->flac_max_cycles=dt;
    return true;
}
static wav_result prime_finish_demand(myy_wav_source *s){
    if(!s->flac_prime_pending)return WAV_OK;
    decoder.read=prime_checkpoint.read;
    unsigned n=0;bool done=false;uint32_t start=frame_cycles();wav_result e;
    do{e=flac_frame_step(&decoder,&prime_slice,4096u,&n,&done);}while(!e&&!done);
    prime_slice_cycles+=frame_cycles()-start;
    if(e||!n){flac_diag(s);s->flac_prime_rollback++;prime_abort(s);return e?e:WAV_FORMAT;}
    prime_publish(s,n,true);return WAV_OK;
}
void myy_wav_hires_end(myy_wav_source *s){
    if(!s)return;
    if(s->flac&&flac_owner==s){wide_live_abort(s);decoder.read=read_at;decoder.frame_limit=0;}
    s->hires_cache_only=false;
}
#if MYY_MP3_PLAYER
static bool mp3_scan_read(void *p,uint64_t off,uint8_t *buf,unsigned n){
#ifdef ESP_PLATFORM
    myy_rwdt_feed();
#endif
    return read_at(p,off,buf,n);
}
#endif
static bool suffix(const char *name,const char *ext){
    unsigned n=0,k=0;while(name[n])n++;while(ext[k])k++;
    return n>=k&&match(name+n-k,ext);
}
static myy_dsd_state dsd_state;
static FLAC_EXT uint8_t dsd_blk[2][4096];
static FLAC_EXT uint8_t dsd_dff_buf[256u*2u*8u];
unsigned myy_source_format(const char *name){
    if(suffix(name,".WAV"))return 1;
    if(suffix(name,".FLAC"))return 2;
#if MYY_MP3_PLAYER
    if(suffix(name,".MP3"))return 3;
#endif
    if(suffix(name,".AIF")||suffix(name,".AIFF"))return 4;
    if(suffix(name,".DSF"))return 5;
    if(suffix(name,".DFF"))return 6;
    return 0;
}
#if MYY_FLAC_CONTINUOUS
#define CROSS_FLAC_BLOCK 4096u
/* Sparse metadata and compressed prefix staging, cache-only. Retry the
 * private decoder from the beginning after each missing window arrives. */
#define CROSS_FLAC_STAGE_MAX 40960u
#define CROSS_FLAC_STAGE_RECORDS 144u
static FLAC_EXT flac_decoder cross_flac_decoder;
static FLAC_EXT int32_t cross_flac_samples[2][CROSS_FLAC_BLOCK];
static fs_entry cross_flac_entry;
static st_service *cross_flac_service;
static unsigned cross_flac_count;
static uint32_t cross_flac_cycles;
static bool cross_flac_valid;
typedef struct {uint64_t off;unsigned len,at,filled;} cross_flac_segment;
static FLAC_EXT uint8_t cross_flac_stage[CROSS_FLAC_STAGE_MAX];
static FLAC_EXT cross_flac_segment cross_flac_segments[CROSS_FLAC_STAGE_RECORDS];
static st_service *stage_service;
static fs_entry stage_entry;
static uint32_t stage_owner;
static unsigned stage_count,stage_bytes,stage_stalls,stage_attempts;
static uint64_t stage_need;
static bool stage_need_valid,stage_blocked;
void myy_flac_successor_cancel(void){
    stage_service=0;stage_count=stage_bytes=stage_stalls=stage_attempts=0;stage_need_valid=stage_blocked=false;cross_flac_valid=false;
}
static bool stage_matches(const myy_wav_source *s,const fs_entry *e){
    return s&&s->live&&e&&stage_service==s->service&&stage_owner==s->handle&&
        stage_entry.first==e->first&&stage_entry.size==e->size&&stage_entry.valid==e->valid&&
        stage_entry.contiguous==e->contiguous;
}
bool myy_flac_successor_need(const myy_wav_source *s,const fs_entry *e,uint64_t *off){
    if(!off||!stage_matches(s,e)||!s->service->online||s->service->fault||
       !stage_need_valid||stage_blocked)return false;
    *off=stage_need;return true;
}
typedef struct {st_service *st;uint32_t handle,start;unsigned calls;} cross_flac_reader;
static bool cross_flac_read(void *ctx,uint64_t off,uint8_t *out,unsigned n){
    cross_flac_reader *r=ctx;
    if(!n||n>FLAC_INPUT_BYTES||++r->calls>CROSS_FLAC_STAGE_RECORDS||
       off>stage_entry.valid||n>stage_entry.valid-off||frame_cycles()-r->start>6400000u)return false;
    unsigned i;
    for(i=0;i<stage_count;i++)if(cross_flac_segments[i].off==off&&cross_flac_segments[i].len==n)break;
    if(i==stage_count){
        if(i==CROSS_FLAC_STAGE_RECORDS||n>CROSS_FLAC_STAGE_MAX-stage_bytes)return false;
        cross_flac_segments[i]=(cross_flac_segment){off,n,stage_bytes,0};
        stage_count++;stage_bytes+=n;
    }
    cross_flac_segment *seg=&cross_flac_segments[i];
    /* Preserve already cached sectors across successor-window replacement. */
    while(seg->filled<n){
        uint64_t at=off+seg->filled;unsigned take=512u-(unsigned)(at%512u);
        if(take>n-seg->filled)take=n-seg->filled;
        if(!st_read_cached_at(r->st,r->handle,at,cross_flac_stage+seg->at+seg->filled,take)){
            stage_need=at;stage_need_valid=true;return false;
        }
        seg->filled+=take;
    }
    for(unsigned j=0;j<n;j++)out[j]=cross_flac_stage[seg->at+j];
    return true;
}
static bool cross_flac_match(myy_wav_source *s,const fs_entry *e){
    return s&&s->live&&s->info.bits!=32u&&
        (s->flac?flac_owner==s:(MYY_CROSS_FORMAT&&!flac_owner))&&e&&!e->dir&&e->size==e->valid&&
        myy_source_format(e->name)==2u&&s->service->online&&!s->service->fault&&
        (s->info.rate==32000u||s->info.rate==44100u||s->info.rate==48000u);
}
bool myy_flac_successor_prepare(myy_wav_source *s,const fs_entry *e,wav_info *info,uint8_t *raw,uint32_t *words){
    cross_flac_valid=false;
    if(!info||!raw||!words||!cross_flac_match(s,e)){myy_flac_successor_cancel();return false;}
    if(!stage_matches(s,e)){
        myy_flac_successor_cancel();stage_service=s->service;stage_owner=s->handle;stage_entry=*e;
    }
    if(stage_blocked)return false;
    cross_flac_reader r={.st=s->service,.start=frame_cycles()};
    if(st_open(r.st,e,&r.handle))return false;
    /* Do not replay a partly decoded frame while the same missing sector
     * is still absent. Both idle stalls and progressing retries are bounded. */
    if(stage_need_valid){
        uint8_t probe;
        if(!st_read_cached_at(r.st,r.handle,stage_need,&probe,1u)){
            (void)st_close(r.st,r.handle);
            if(++stage_stalls>=8u){stage_blocked=true;stage_need_valid=false;}
            return false;
        }
    }
    stage_stalls=0;stage_need_valid=false;
    if(++stage_attempts>24u){stage_blocked=true;(void)st_close(r.st,r.handle);return false;}
    uint32_t start=frame_cycles();wav_info w;
    /* flac_open only parses metadata; no sample writes before flac_frame.
     * Bind private planes before any decode, never touch the active planes. */
    bool ok=!flac_open(&cross_flac_decoder,cross_flac_read,&r,e->size,frame_samples,&w)&&
        w.rate==s->info.rate&&w.bits==s->info.bits&&w.channels==s->info.channels&&w.align==s->info.align&&
        cross_flac_decoder.max_block<=CROSS_FLAC_BLOCK&&
        flac_set_planes(&cross_flac_decoder,cross_flac_samples[0],cross_flac_samples[1],CROSS_FLAC_BLOCK)&&
        !flac_frame(&cross_flac_decoder,&cross_flac_count)&&cross_flac_count>=256u&&w.frames>cross_flac_count;
    cross_flac_cycles=frame_cycles()-start;
    if(st_close(r.st,r.handle))ok=false;
    /* The temporary reader is no longer live. Only take can rebind it. */
    cross_flac_decoder.ctx=0;cross_flac_decoder.read=0;
    if(!ok||cross_flac_cycles>6400000u){
        /* Only explicit cache misses are retryable. */
        if(!stage_need_valid||cross_flac_cycles>6400000u){stage_blocked=true;stage_need_valid=false;}
        return false;
    }
    unsigned b=w.bits/8u;uint8_t *q=raw;
    for(unsigned i=0;i<256u;i++){
        uint32_t l=(uint32_t)cross_flac_samples[0][i],rr=(uint32_t)cross_flac_samples[1][i];
        for(unsigned j=0;j<b;j++)*q++=(uint8_t)(l>>(8u*j));
        if(w.channels==2u)for(unsigned j=0;j<b;j++)*q++=(uint8_t)(rr>>(8u*j));
        words[2u*i]=l<<(32u-w.bits);words[2u*i+1u]=rr<<(32u-w.bits);
    }
    *info=w;cross_flac_entry=*e;cross_flac_service=r.st;cross_flac_valid=true;return true;
}
bool myy_flac_successor_take(myy_wav_source *s,const fs_entry *e,unsigned frames,const uint8_t *raw){
    if(!cross_flac_valid||!cross_flac_match(s,e)||!stage_matches(s,e)||!raw||!frames||frames>256u||
       !myy_source_cross_exhausted(s)||(s->flac&&decoder.decoded!=s->info.frames)||cross_flac_service!=s->service||
       e->first!=cross_flac_entry.first||e->size!=cross_flac_entry.size||e->valid!=cross_flac_entry.valid||
       e->contiguous!=cross_flac_entry.contiguous)return false;
    st_service *st=s->service;uint32_t h;
    if(!hash_drain()||st_open(st,e,&h))return false;
    /* No failing operations after the old handle is released. Copy the
     * verified frame and the unread compressed input window; bind to live s. */
    myy_wav_close(s);file_window.count=0;
    decoder=cross_flac_decoder;
    decoder.read=read_at;decoder.ctx=s;
    bool fast=false;
#if MYY_FLAC_FAST_SRAM
    fast=decoder.max_block<=FLAC_FAST_BLOCK;
    decoder.sample[0]=fast?fast_samples[0]:frame_samples[0];
    decoder.sample[1]=fast?fast_samples[1]:frame_samples[1];
#else
    decoder.sample[0]=frame_samples[0];decoder.sample[1]=frame_samples[1];
#endif
    for(unsigned c=0;c<2u;c++)for(unsigned i=0;i<cross_flac_count;i++)decoder.sample[c][i]=cross_flac_samples[c][i];
    *s=(myy_wav_source){.service=st,.handle=h,.info=decoder.info,.frames=frames,.live=true,.flac=true,
        .flac_fast=fast,.flac_indexed=decoder.seekpoints!=0,.flac_md5_status=decoder.md5_present?1u:0u,
        .flac_blocks=1u,.flac_max_block=decoder.max_block,.flac_max_cycles=cross_flac_cycles,
        .flac_total_cycles=cross_flac_cycles,.frame_pos=frames,.frame_count=cross_flac_count};
    flac_owner=s;flac_md5_init(&stream_md5);flac_player_policy(s);flac_diag(s);
    if(decoder.md5_present&&!hash_submit(raw,frames*s->info.align,false)){myy_wav_close(s);return false;}
    cross_flac_valid=false;return true;
}
#endif
#if MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME
unsigned myy_wav_prime_hits(void){return mp3_decoder_prime_hits();}
unsigned myy_wav_prime_count(void){return mp3_decoder_prime_count();}
/* The next-track cache may contain a large ID3 tag or only half a frame.
 * Preserve a bounded staged prefix across async window replacement. No
 * storage command or change to the live file cursor is permitted here. */
static bool next_matches(st_service *st,const fs_entry *e){
    return next_ready&&e&&next_service==st&&next_first==e->first&&
        next_size==e->size&&next_valid==e->valid&&next_contiguous==e->contiguous&&
        next_count==mp3_decoder_prime_count();
}
bool myy_wav_prime_need(st_service *st,const fs_entry *e,uint64_t *off){
    if(!off||!st||!st->online||st->fault||!next_matches(st,e)||!next_need_valid||next_finished)return false;
    *off=next_need;return true;
}
bool myy_wav_prime_spec(st_service *st,const fs_entry *e,unsigned *rate,unsigned *channels,unsigned *frames){
    if(!rate||!channels||!frames||!st||!st->online||st->fault||!next_matches(st,e)||!next_count)return false;
    *rate=next_header.rate;*channels=next_header.channels;*frames=next_count*1152u;
    return true;
}
/* Split at logical sector boundaries, so a frame crossing the single
 * successor ahead window does not endlessly miss both halves. */
static bool next_fill(st_service *st,uint32_t h,unsigned target){
    while(next_bytes<target){
        uint64_t off=next_off+next_bytes;
        unsigned n=512u-(unsigned)(off%512u);
        if(n>target-next_bytes)n=target-next_bytes;
        if(!st_successor_cached(st,h,off,next_mp3_bytes+next_bytes,n)){
            next_need=off;next_need_valid=true;return false;
        }
        next_bytes+=n;
    }
    return true;
}
unsigned myy_wav_prime_next_mp3(st_service *st,const fs_entry *e){
    if(!st||!st->online||st->fault||!e||e->dir||myy_source_format(e->name)!=3u||e->valid<10u){
        next_ready=false;next_need_valid=false;mp3_decoder_prime_clear();return 0;
    }
    if(!next_matches(st,e)){
#if MYY_MP3_CONTINUOUS && MYY_MP3_GAPLESS_TRIM
        ++next_epoch;
#endif
        next_service=st;next_first=e->first;next_size=e->size;next_valid=e->valid;next_contiguous=e->contiguous;
        next_ready=true;next_finished=next_id3_known=next_need_valid=false;
        next_off=next_start=next_count=next_bytes=0;next_header=(mp3_header){0};mp3_decoder_prime_clear();
    }
    if(next_finished||next_count==MYY_MP3_PRIME_MAX)return 2;
    uint32_t h;if(st_open(st,e,&h))return 0;
    uint8_t tag[10];bool ok=false;
    next_need_valid=false;
    if(!next_id3_known){
        if(!st_read_cached_at(st,h,0,tag,sizeof tag)){next_need=0;next_need_valid=true;goto done;}
        if(tag[0]=='I'&&tag[1]=='D'&&tag[2]=='3'){
            if(tag[3]<2u||tag[3]>4u||tag[4]==255u||((tag[6]|tag[7]|tag[8]|tag[9])&128u)){next_finished=true;goto done;}
            next_off=10u+((uint32_t)tag[6]<<21)+((uint32_t)tag[7]<<14)+((uint32_t)tag[8]<<7)+tag[9];
            if(tag[3]==4u&&(tag[5]&16u))next_off+=10u;
        }
        next_id3_known=true;
    }
    if(next_off>e->valid||e->valid-next_off<4u){next_finished=true;goto done;}
    if(!next_fill(st,h,4u))goto done;
    mp3_header frame;
    if(mp3_parse_header(next_mp3_bytes,&frame)||frame.bytes>e->valid-next_off||
       (next_count&&(frame.rate!=next_header.rate||frame.channels!=next_header.channels))){
        next_finished=true;goto done;
    }
    if(!next_fill(st,h,frame.bytes))goto done;
    ok=mp3_decoder_prime(next_mp3_bytes,&frame);
    if(ok){if(!next_count)next_start=next_off;next_header=frame;next_off+=frame.bytes;next_bytes=0;next_count=mp3_decoder_prime_count();}
    else next_finished=true;
done:
    (void)st_close(st,h);
    return ok?1u:next_finished?2u:0u;
}
#if MYY_MP3_CONTINUOUS
/* Separate scan scratch and a private first-frame snapshot. No active index,
 * file cursor or decoder is modified until the successor is committed. */
static FLAC_EXT uint8_t cross_mp3_frame[MYY_MP3_MAX_FRAME_BYTES];
static mp3_stream cross_mp3_stream;
static mp3_header cross_mp3_header;
static wav_info cross_mp3_info;
static fs_entry cross_mp3_entry;
static st_service *cross_mp3_service;
static bool cross_mp3_valid;
#if MYY_MP3_GAPLESS_TRIM
/* A bounded cache-only full physical scan; no synchronous I/O while playing.
 * Longer tagged successors fall back to the ordinary verified open path. */
#define CROSS_MP3_TRIM_MAX 16384u
static FLAC_EXT mp3_index cross_mp3_index;
static FLAC_EXT uint8_t cross_mp3_prefix[MYY_MP3_PRIME_MAX][MYY_MP3_MAX_FRAME_BYTES];
static mp3_header cross_mp3_headers[MYY_MP3_PRIME_MAX];
static uint64_t cross_mp3_after[MYY_MP3_PRIME_MAX];
static mp3_gapless_plan cross_mp3_trim;
static unsigned cross_mp3_prefix_count;
#endif
typedef struct {st_service *st;uint32_t h;unsigned calls;} cross_mp3_reader;
static bool cross_mp3_read(void *ctx,uint64_t off,uint8_t *out,unsigned n){
    cross_mp3_reader *r=ctx;
    return ++r->calls<=64u&&st_read_cached_at(r->st,r->h,off,out,n);
}
static bool cross_mp3_match(myy_wav_source *s,const fs_entry *e){
    return s&&s->live&&
        (s->mp3?(s==mp3_owner&&s->mp3_fast):(MYY_CROSS_FORMAT&&!mp3_owner))&&e&&!e->dir&&
        e->valid==e->size&&s->info.bits==24u&&next_matches(s->service,e)&&
        s->service->online&&!s->service->fault&&next_count>=2u&&
        next_header.rate==s->info.rate&&next_header.channels==s->info.channels;
}

#if MYY_MP3_GAPLESS_TRIM
/* Long successors: one bounded cache-only transaction, tied to both the
 * live handle and the independently primed candidate. No reused index after
 * a source restart or candidate replacement. Chained files use bounded
 * resident FAT traversal with an independent cursor. */
#define CROSS_MP3_SCAN_HEADERS 32u
#define CROSS_MP3_PREFIX_SLICES 8u
static struct {
    st_service *st;
    uint32_t owner,epoch;
    unsigned phase,prefix,have,header_have,offers,misses;
    uint32_t max_cycles;
    uint64_t pos,need;
    bool waiting;
    uint8_t header[4];
    mp3_gapless_hint hint;
} long_trim;
enum {LT_PREFIX=1,LT_SCAN,LT_DONE,LT_REJECT};
void myy_mp3_successor_cancel(void){long_trim.phase=0;long_trim.waiting=false;cross_mp3_valid=false;}
static bool long_trim_matches(const myy_wav_source *s,const fs_entry *e){
    return s&&e&&long_trim.phase&&long_trim.st==s->service&&long_trim.owner==s->handle&&
        long_trim.epoch==next_epoch&&next_matches(s->service,e);
}
bool myy_mp3_successor_need(const myy_wav_source *s,const fs_entry *e,uint64_t *off){
    if(!off||!long_trim_matches(s,e)||!long_trim.waiting||long_trim.phase==LT_REJECT||long_trim.phase==LT_DONE)return false;
    *off=long_trim.need;return true;
}
static bool lt_read(st_service *st,uint32_t h,uint64_t off,uint8_t *out,unsigned n){
    if(st_successor_cached(st,h,off,out,n))return true;
    long_trim.need=off;long_trim.waiting=true;long_trim.misses++;return false;
}
static bool lt_index_add(uint64_t pos){
    if(cross_mp3_index.count%MYY_MP3_INDEX_STRIDE==0u){
        if(cross_mp3_index.used>=MYY_MP3_INDEX_CAP)return false;
        cross_mp3_index.offsets[cross_mp3_index.used++]=(uint32_t)pos;
    }
    cross_mp3_index.count++;return true;
}
static bool long_trim_prepare(myy_wav_source *s,const fs_entry *e,wav_info *info,uint8_t *raw,uint32_t *words,const mp3_gapless_hint *hint){
    if(e->size>MYY_MP3_MAX_SCAN_BYTES||e->valid!=e->size||
       next_count!=MYY_MP3_PRIME_MAX)return false;
    if(!long_trim_matches(s,e)){
        long_trim.phase=LT_PREFIX;long_trim.st=s->service;long_trim.owner=s->handle;long_trim.epoch=next_epoch;
        long_trim.prefix=long_trim.have=long_trim.header_have=0u;long_trim.pos=next_start;
        long_trim.hint=*hint;long_trim.waiting=false;
        long_trim.offers=long_trim.misses=long_trim.max_cycles=0u;
        cross_mp3_index.used=cross_mp3_index.count=0u;cross_mp3_index.pos=next_start;
    }
    if(long_trim.phase==LT_REJECT)return false;
    st_service *st=s->service;uint32_t h;
    if(st_open(st,e,&h))return false;
    uint32_t started=frame_cycles();long_trim.offers++;
    long_trim.waiting=false;
    /* Recheck each compressed prefix frame byte-for-byte against the
     * independent decoder. Preserve partial bytes across window eviction. */
    if(long_trim.phase==LT_PREFIX){
        for(unsigned budget=0;budget<CROSS_MP3_PREFIX_SLICES&&long_trim.prefix<next_count;budget++){
            unsigned i=long_trim.prefix;
            if(!long_trim.have){
                if(!mp3_decoder_prime_snapshot(i,cross_mp3_frame,&cross_mp3_headers[i]))goto reject;
            }
            unsigned bytes=cross_mp3_headers[i].bytes;
            if(long_trim.pos>e->size||bytes>e->size-long_trim.pos)goto reject;
            uint64_t off=long_trim.pos+long_trim.have;
            unsigned n=512u-(unsigned)(off%512u);
            if(n>bytes-long_trim.have)n=bytes-long_trim.have;
            if(!lt_read(st,h,off,cross_mp3_prefix[i]+long_trim.have,n))goto pending;
            long_trim.have+=n;
            if(long_trim.have==bytes){
                if(!mp3_decoder_prime_peek_at(i,cross_mp3_prefix[i],&cross_mp3_headers[i])||
                   !lt_index_add(long_trim.pos))goto reject;
                long_trim.pos+=bytes;cross_mp3_after[i]=long_trim.pos;
                long_trim.prefix++;long_trim.have=0u;
            }
        }
        if(long_trim.prefix<next_count)goto pending;
        if(long_trim.pos!=next_off)goto reject;
        long_trim.phase=LT_SCAN;
    }
    if(long_trim.phase==LT_SCAN){
        for(unsigned budget=0;budget<CROSS_MP3_SCAN_HEADERS&&long_trim.pos<e->size;budget++){
            uint64_t pos=long_trim.pos;
            if(e->size-pos<4u)goto reject;
            while(long_trim.header_have<4u){
                uint64_t off=pos+long_trim.header_have;
                unsigned n=512u-(unsigned)(off%512u);
                if(n>4u-long_trim.header_have)n=4u-long_trim.header_have;
                if(!lt_read(st,h,off,long_trim.header+long_trim.header_have,n))goto pending;
                long_trim.header_have+=n;
            }
            long_trim.header_have=0u;
            if(e->size-pos==128u&&long_trim.header[0]=='T'&&long_trim.header[1]=='A'&&long_trim.header[2]=='G'){
                long_trim.phase=LT_DONE;break;
            }
            mp3_header frame;
            if(mp3_parse_header(long_trim.header,&frame)||frame.rate!=next_header.rate||
               frame.channels!=next_header.channels||frame.bytes>e->size-pos||!lt_index_add(pos))goto reject;
            long_trim.pos+=frame.bytes;
            if(cross_mp3_index.count>hint->encoded_frames+1u)goto reject;
        }
        if(long_trim.pos==e->size)long_trim.phase=LT_DONE;
        if(long_trim.phase!=LT_DONE)goto pending;
    }
    cross_mp3_index.pos=long_trim.pos;
    if(!mp3_gapless_make_plan(&long_trim.hint,cross_mp3_index.count,&cross_mp3_trim)||
       cross_mp3_trim.end-cross_mp3_trim.begin<256u||
       cross_mp3_trim.begin+256u>next_count*1152u)goto reject;
    cross_mp3_prefix_count=(unsigned)((cross_mp3_trim.begin+255u)/1152u)+1u;
    if(!mp3_decoder_prime_peek_at(0,cross_mp3_prefix[0],&cross_mp3_headers[0]))goto reject;
    cross_mp3_header=cross_mp3_headers[0];
    for(unsigned i=0;i<cross_mp3_header.bytes;i++)cross_mp3_frame[i]=cross_mp3_prefix[0][i];
    cross_mp3_stream=(mp3_stream){.start=next_start,.end=long_trim.pos,.pos=next_start,
        .rate=next_header.rate,.channels=next_header.channels,.count=cross_mp3_index.count,.gapless=long_trim.hint};
    cross_mp3_info=(wav_info){.offset=next_start,.frames=(uint64_t)cross_mp3_index.count*1152u,
        .bytes=(uint64_t)cross_mp3_index.count*1152u*next_header.channels*3u,
        .rate=next_header.rate,.channels=next_header.channels,.bits=24u,.align=next_header.channels*3u};
    for(unsigned done=0;done<256u;){
        unsigned pos=(unsigned)cross_mp3_trim.begin+done,i=pos/1152u,off=pos%1152u,n=1152u-off;
        if(n>256u-done)n=256u-done;
        const float *pcm=mp3_decoder_prime_peek_at(i,cross_mp3_prefix[i],&cross_mp3_headers[i]);
        if(!pcm||!mp3_pack24(pcm+off*next_header.channels,n,next_header.channels,raw+done*cross_mp3_info.align,words+done*2u))goto reject;
        done+=n;
    }
    if(st_close(st,h))goto reject_closed;
    *info=cross_mp3_info;cross_mp3_entry=*e;cross_mp3_service=st;cross_mp3_valid=true;
#ifdef ESP_PLATFORM
    uint32_t cycles=frame_cycles()-started;if(cycles>long_trim.max_cycles)long_trim.max_cycles=cycles;
    esp_rom_printf("MYYK CROSS MP3 LONG_SCAN RESULT=PASS FILE_BYTES=%u HEADERS=%u OFFERS=%u MISSES=%u MAX_CYCLES=%u CACHE_ONLY=1\n",
        (unsigned)e->size,cross_mp3_index.count,long_trim.offers,long_trim.misses,(unsigned)long_trim.max_cycles);
#else
    (void)started;
#endif
    return true;
pending:
    /* Request the exact missing sector, or the next scan/prefix position
     * when the per-offer work budget has been consumed. */
    if(!long_trim.waiting){long_trim.need=long_trim.pos+(long_trim.phase==LT_PREFIX?long_trim.have:long_trim.header_have);long_trim.waiting=true;}
    if(st_close(st,h))goto reject_closed;
    {uint32_t cycles=frame_cycles()-started;if(cycles>long_trim.max_cycles)long_trim.max_cycles=cycles;}
    return false;
reject:
    (void)st_close(st,h);
reject_closed:
    long_trim.phase=LT_REJECT;long_trim.waiting=false;
#ifdef ESP_PLATFORM
    esp_rom_printf("MYYK CROSS MP3 LONG_SCAN RESULT=REJECT FILE_BYTES=%u HEADERS=%u OFFERS=%u CACHE_ONLY=1\n",
        (unsigned)e->size,cross_mp3_index.count,long_trim.offers);
#endif
    return false;
}
#endif

bool myy_mp3_successor_prepare(myy_wav_source *s,const fs_entry *e,wav_info *info,uint8_t *raw,uint32_t *words){
    cross_mp3_valid=false;
    if(!info||!raw||!words||!cross_mp3_match(s,e))return false;
#if MYY_MP3_GAPLESS_TRIM
    if(e->size>CROSS_MP3_TRIM_MAX){
        mp3_header first;mp3_gapless_hint hint;
        if(mp3_decoder_prime_snapshot(0,cross_mp3_frame,&first)&&mp3_parse_gapless_hint(cross_mp3_frame,first.bytes,&hint))
            return long_trim_prepare(s,e,info,raw,words,&hint);
    }
#endif
    cross_mp3_reader r={.st=s->service};
    if(st_open(r.st,e,&r.h))return false;
    /* The staged prefix already validated the ID3 start and consecutive
     * MPEG headers. Do not demand a new 16-frame index scan (or reread a
     * large ID3 tag). Duration is provisional until physical EOF/indexing. */
    bool ok=next_start<next_off&&next_off<=e->valid&&e->size<=MYY_MP3_MAX_SCAN_BYTES;
    if(ok){
        uint64_t count=(e->size-next_start)*next_count/(next_off-next_start);
        if(count<next_count)count=next_count;
        cross_mp3_stream=(mp3_stream){.start=next_start,.pos=next_start,.end=e->size,
            .rate=next_header.rate,.channels=next_header.channels,.count=(unsigned)count};
        ok=!mp3_read_frame(&cross_mp3_stream,cross_mp3_read,&r,cross_mp3_frame,&cross_mp3_header);
        if(ok){
            (void)mp3_parse_gapless_hint(cross_mp3_frame,cross_mp3_header.bytes,&cross_mp3_stream.gapless);
            cross_mp3_info=(wav_info){.offset=next_start,.bytes=count*1152u*next_header.channels*3u,
                .frames=count*1152u,.rate=next_header.rate,.channels=next_header.channels,.bits=24u,.align=next_header.channels*3u};
        }
    }
#if MYY_MP3_GAPLESS_TRIM
    cross_mp3_trim=(mp3_gapless_plan){0};cross_mp3_prefix_count=0;
    if(ok&&cross_mp3_stream.gapless.valid){
        mp3_stream checked;wav_info exact;mp3_scan_stats stats;
        ok=e->size<=CROSS_MP3_TRIM_MAX&&
            !mp3_scan_buffered_indexed(cross_mp3_read,&r,e->size,&checked,&exact,mp3_scan_window,4096u,&stats,&cross_mp3_index)&&
            checked.start==next_start&&checked.rate==next_header.rate&&checked.channels==next_header.channels&&
            mp3_gapless_make_plan(&checked.gapless,checked.count,&cross_mp3_trim)&&
            cross_mp3_trim.end-cross_mp3_trim.begin>=256u&&
            cross_mp3_trim.begin+256u<=next_count*1152u;
        if(ok){
            cross_mp3_stream=checked;cross_mp3_info=exact;
            unsigned needed=(unsigned)((cross_mp3_trim.begin+255u)/1152u)+1u;
            for(unsigned i=0;i<needed&&ok;i++){
                ok=!mp3_read_frame(&cross_mp3_stream,cross_mp3_read,&r,cross_mp3_prefix[i],&cross_mp3_headers[i])&&
                    mp3_decoder_prime_peek_at(i,cross_mp3_prefix[i],&cross_mp3_headers[i]);
                cross_mp3_after[i]=cross_mp3_stream.pos;
            }
            if(ok){
                cross_mp3_prefix_count=needed;
                for(unsigned done=0;done<256u;){
                    unsigned pos=(unsigned)cross_mp3_trim.begin+done,i=pos/1152u,off=pos%1152u,n=1152u-off;
                    if(n>256u-done)n=256u-done;
                    const float *pcm=mp3_decoder_prime_peek_at(i,cross_mp3_prefix[i],&cross_mp3_headers[i]);
                    if(!pcm||!mp3_pack24(pcm+off*exact.channels,n,exact.channels,raw+done*exact.align,words+done*2u)){ok=false;break;}
                    done+=n;
                }
            }
        }
    }
#endif
    if(st_close(r.st,r.h))ok=false;
    if(!ok)return false;
#if MYY_MP3_GAPLESS_TRIM
    if(!cross_mp3_trim.valid)
#endif
    {
        const float *pcm=mp3_decoder_prime_peek(cross_mp3_frame,&cross_mp3_header);
        if(!pcm||!mp3_pack24(pcm,256u,cross_mp3_info.channels,raw,words))return false;
    }
    *info=cross_mp3_info;cross_mp3_entry=*e;cross_mp3_service=r.st;cross_mp3_valid=true;
    return true;
}
bool myy_mp3_successor_take(myy_wav_source *s,const fs_entry *e,unsigned frames){
    if(!cross_mp3_valid||!cross_mp3_match(s,e)||!myy_source_cross_exhausted(s)||
       !frames||frames>256u||cross_mp3_service!=s->service||
       e->first!=cross_mp3_entry.first||e->size!=cross_mp3_entry.size||
       e->valid!=cross_mp3_entry.valid||e->contiguous!=cross_mp3_entry.contiguous||
       !mp3_decoder_prime_peek(cross_mp3_frame,&cross_mp3_header))return false;
#if MYY_MP3_GAPLESS_TRIM
    unsigned last=0;
    if(cross_mp3_trim.valid){
        last=(unsigned)(cross_mp3_trim.begin+frames-1u)/1152u;
        if(last>=cross_mp3_prefix_count)return false;
        for(unsigned i=0;i<=last;i++)if(!mp3_decoder_prime_peek_at(i,cross_mp3_prefix[i],&cross_mp3_headers[i]))return false;
    }
#endif
    uint32_t h;st_service *st=s->service;
    if(st_open(st,e,&h))return false;
    /* All I/O and identity checks precede the single decoder handoff. The old
     * source is already exhausted; if the FPU gate fails it can still finish
     * normally, without reading from the old decoder again. */
    #ifdef ESP_PLATFORM
    if(!s->mp3&&!myy_mp3_fpu_check()){(void)st_close(st,h);cross_mp3_valid=false;return false;}
#endif
    unsigned hits=mp3_decoder_prime_hits();const float *pcm=0;
    mp3_decoder_reset();
#if MYY_MP3_GAPLESS_TRIM
    if(cross_mp3_trim.valid){
        for(unsigned i=0;i<=last;i++){
            if(mp3_decoder_frame(cross_mp3_prefix[i],&cross_mp3_headers[i],&pcm)||!pcm||mp3_decoder_prime_hits()!=hits+i+1u){
                (void)st_close(st,h);cross_mp3_valid=false;return false;
            }
        }
    }else
#endif
    if(mp3_decoder_frame(cross_mp3_frame,&cross_mp3_header,&pcm)||!pcm||mp3_decoder_prime_hits()!=hits+1u){
        (void)st_close(st,h);cross_mp3_valid=false;return false;
    }
    myy_wav_close(s);
    mp3=cross_mp3_stream;mp3_samples=pcm;
    mp3_offsets.used=mp3_offsets.count=1u;mp3_offsets.offsets[0]=(uint32_t)mp3.start;mp3_offsets.pos=mp3.pos;
    *s=(myy_wav_source){.service=st,.handle=h,.info=cross_mp3_info,.frames=frames,.live=true,.mp3=true,
        .mp3_fast=true,.mp3_estimated=true,.frame_pos=frames,.frame_count=cross_mp3_header.samples,
        .mp3_blocks=1u,.mp3_cache_at=UINT64_MAX,
        .mp3_gapless_count=mp3.gapless.valid?mp3.gapless.encoded_frames:0u,
        .mp3_gapless_delay=mp3.gapless.valid?mp3.gapless.delay:0u,
        .mp3_gapless_padding=mp3.gapless.valid?mp3.gapless.padding:0u};
#if MYY_MP3_GAPLESS_TRIM
    if(cross_mp3_trim.valid){
        mp3.pos=cross_mp3_after[last];
        mp3_offsets.used=cross_mp3_index.used;mp3_offsets.count=cross_mp3_index.count;mp3_offsets.pos=cross_mp3_index.pos;
        for(unsigned i=0;i<cross_mp3_index.used;i++)mp3_offsets.offsets[i]=cross_mp3_index.offsets[i];
        s->trim_active=s->trim_count_verified=s->mp3_indexed=true;s->mp3_estimated=false;
        s->trim_begin=cross_mp3_trim.begin;s->trim_end=cross_mp3_trim.end;
        s->frames=s->trim_begin+frames;s->frame_pos=(unsigned)(s->frames-(uint64_t)last*1152u);
        s->frame_count=cross_mp3_headers[last].samples;s->mp3_blocks=last+1u;
    }
#endif
    mp3_owner=s;next_ready=false;cross_mp3_valid=false;return true;
}
#endif
#endif
#if MYY_MP3_PLAYER
static void mp3_open_finalize(myy_wav_source *s){
    if(!s->mp3_fast||s->mp3_indexed){
        mp3_gapless_plan plan;
        s->trim_count_verified=mp3.gapless.valid&&mp3.count==mp3.gapless.encoded_frames+1u;
        if(mp3_gapless_make_plan(&mp3.gapless,mp3.count,&plan)){
            s->trim_begin=plan.begin;s->trim_end=plan.end;
#if MYY_MP3_GAPLESS_TRIM
            s->trim_active=true;
#endif
        }
    }
}
#endif
wav_result myy_wav_open_step(myy_wav_source *s){
#if MYY_MP3_PLAYER && MYY_MP3_GAPLESS_TRIM
    if(!s||!s->live||!s->mp3_open_pending||mp3_owner!=s)return WAV_RANGE;
    bool done=false;mp3_scan_stats extra;
    wav_result e=mp3_index_step(&mp3,mp3_scan_read,s,&mp3_offsets,mp3_scan_window,sizeof(mp3_scan_window),&extra,&done);
    s->mp3_index_reads+=extra.reads;s->mp3_index_headers+=extra.headers;
    if(e){myy_wav_close(s);return e;}
    if(done){s->mp3_indexed=true;s->mp3_estimated=false;s->mp3_open_pending=false;
        s->info.frames=(uint64_t)mp3.count*1152u;s->info.bytes=s->info.frames*s->info.align;
        mp3_open_finalize(s);
    }
    return WAV_OK;
#else
    (void)s;return WAV_UNSUPPORTED;
#endif
}
static wav_result wav_open_entry_impl(myy_wav_source *s,st_service *st,const fs_entry *selected,bool deferred){
    (void)deferred;
    if(!s||s->live||!st||!st->online||!selected||selected->dir)return WAV_RANGE;
    unsigned format=myy_source_format(selected->name);
    if(!format)return WAV_UNSUPPORTED;
    bool flac=format==2,is_mp3=format==3,is_aiff=format==4,is_dsf=format==5,is_dff=format==6;
    bool is_dsd=is_dsf||is_dff;
#if MYY_MP3_PLAYER
    if(is_mp3&&mp3_owner)return WAV_RANGE;
#endif
    if(flac&&flac_owner)return WAV_RANGE;
    if(flac&&!hash_prepare())return WAV_IO;
    if(st_open(st,selected,&s->handle))return WAV_IO;
#if MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME
    next_ready=false;
    if(!is_mp3)mp3_decoder_prime_clear();
#endif
    file_window.count=0;
    s->service=st;s->live=true;s->frames=0;s->mp3_preroll_min=0;s->flac=flac;s->mp3=is_mp3;s->dsd=is_dsd;s->mp3_fast=s->mp3_estimated=s->mp3_indexed=s->mp3_indexing=s->mp3_cache_disabled=s->flac_indexed=s->mp3_index_reused=false;s->boot_perf_profile=false;s->mp3_blocks=s->mp3_scan_reads=s->mp3_scan_headers=s->mp3_warmup=s->mp3_index_reads=s->mp3_index_headers=s->mp3_cache_headers=0;s->mp3_cache_at=UINT64_MAX;s->mp3_cache_gen=0;s->flac_md5_status=s->flac_blocks=s->flac_max_block=s->flac_primed_blocks=0;s->flac_prime_attempts=s->flac_prime_cache_miss=s->flac_prime_rollback=s->flac_prime_unsupported=s->flac_prime_budget=s->flac_prime_queue=s->flac_prime_max_cycles=0;s->flac_prime_cycles=s->flac_prime_last_frame=0;s->flac_prime_tried=false;s->flac_slice_pending=false;s->flac_slice_steps=s->flac_slice_max_cycles=0;s->flac_early_pending=s->flac_early_tried=false;s->flac_early_count=s->flac_early_attempts=s->flac_early_hits=s->flac_early_misses=s->flac_early_errors=s->flac_early_drops=s->flac_early_steps=s->flac_early_max_cycles=0;s->flac_early_last=0;s->flac_early_retry_gen=s->flac_early_retries=s->flac_early_short_slices=s->flac_early_demand=0;s->flac_early_retry_pending=false;s->flac_prime_pending=false;s->flac_prime_slices=s->flac_prime_slice_max_cycles=s->flac_prime_demand=s->flac_prime_cancelled=0;s->flac_tail_pos=s->flac_tail_count=s->flac_error_stage=0;s->flac_error_at=s->flac_trailing_bytes=0;s->flac_max_cycles=0;s->flac_total_cycles=0;s->flac_pack_cycles=s->flac_hash_cycles=0;s->flac_pack_max=s->flac_hash_max=s->flac_pack_slices=s->flac_hash_slices=0;s->flac_fast=false;s->frame_pos=s->frame_count=0;
    s->flac_wide_pending=false;s->flac_wide_steps=s->flac_wide_max_cycles=0;
    s->trim_active=s->trim_count_verified=s->hires_cache_only=s->mp3_open_pending=false;s->trim_begin=s->trim_end=0;
    if(flac){flac_owner=s;flac_md5_init(&stream_md5);}
    wav_result e;
#if MYY_MP3_PLAYER
    if(is_mp3){
        mp3_owner=s;
#ifdef ESP_PLATFORM
        if(!myy_mp3_fpu_check()){myy_wav_close(s);return WAV_IO;}
#endif
        mp3_decoder_reset();
        mp3_scan_stats stats;
#if MYY_NORMAL_PLAYER
        e=mp3_open_prefix_indexed(mp3_scan_read,s,selected->size,&mp3,&s->info,mp3_scan_window,sizeof(mp3_scan_window),&stats,&mp3_offsets);
        /* Failed probes must never publish stale global decoder offsets. */
        s->mp3_fast=!e;
        s->mp3_estimated=!e&&mp3.count>stats.headers;
        s->mp3_indexed=!e&&mp3_offsets.pos==mp3.end;
        if(!e&&!s->mp3_indexed)(void)mp3_restore_index(s);
#else
        e=mp3_scan_buffered(mp3_scan_read,s,selected->size,&mp3,&s->info,mp3_scan_window,sizeof(mp3_scan_window),&stats);
#endif
        s->mp3_scan_reads=stats.reads;s->mp3_scan_headers=stats.headers;
        s->mp3_gapless_count=!e&&mp3.gapless.valid?mp3.gapless.encoded_frames:0u;
        s->mp3_gapless_delay=!e&&mp3.gapless.valid?mp3.gapless.delay:0u;
        s->mp3_gapless_padding=!e&&mp3.gapless.valid?mp3.gapless.padding:0u;
#if MYY_MP3_GAPLESS_TRIM
        /* Opt-in qualification: scan physical headers before discarding any
         * samples. Never activate mid-track (would change seek coordinates).
         * No new scan for an absent/unsupported hint. */
        if(!e&&mp3.gapless.valid&&s->mp3_fast&&!s->mp3_indexed){
            s->mp3_open_pending=true;
            if(deferred)return WAV_OK;
            while(s->mp3_open_pending&&!e)e=myy_wav_open_step(s);
        }
#endif
        if(!e)mp3_open_finalize(s);
    }
    else
#endif
    e=flac?source_flac_open(s,selected->size):
      is_dsf?dsf_parse(read_at,s,selected->size,&dsd_state,&s->info):
      is_dff?dff_parse(read_at,s,selected->size,&dsd_state,&s->info):
      is_aiff?aiff_parse(read_at,s,selected->size,&s->info):
      wav_parse(read_at,s,selected->size,&s->info);
    if(flac&&!e){flac_player_policy(s);s->flac_indexed=decoder.seekpoints!=0;s->flac_md5_status=decoder.md5_present?1u:0u;s->flac_max_block=decoder.max_block;
#if MYY_FLAC_FAST_SRAM
        if(s->info.bits!=32u&&decoder.max_block<=FLAC_FAST_BLOCK){s->flac_fast=flac_set_planes(&decoder,fast_samples[0],fast_samples[1],FLAC_FAST_BLOCK);if(!s->flac_fast)e=WAV_FORMAT;}
#endif
    }
    if(!flac&&!is_mp3&&!is_dsd&&!e&&st_seek(st,s->handle,s->info.offset))e=WAV_IO;
    if(e)myy_wav_close(s);
    return e;
}
wav_result myy_wav_open_entry(myy_wav_source *s,st_service *st,const fs_entry *selected){return wav_open_entry_impl(s,st,selected,false);}
wav_result myy_wav_open_entry_deferred(myy_wav_source *s,st_service *st,const fs_entry *selected){return wav_open_entry_impl(s,st,selected,true);}
wav_result myy_wav_open(myy_wav_source *s,st_service *st){
    if(!s||s->live||!st||!st->online)return WAV_RANGE;
    if(fs_root(&st->volume,&root))return WAV_IO;
    for(unsigned i=0;i<256;i++){
        fs_result r=fs_next(&root,&entry);if(r==FS_END)return WAV_RANGE;if(r)return WAV_IO;
        if(entry.dir)continue;
        if(match(entry.name,"MYYPLAY.WAV")||match(entry.name,"MYYPLAY.FLAC")
#if MYY_MP3_PLAYER
           ||match(entry.name,"MYYPLAY.MP3")
#endif
        )return myy_wav_open_entry(s,st,&entry);
    }
    return WAV_RANGE;
}
wav_result myy_wav_read_limit(myy_wav_source *s,uint8_t *raw,uint32_t *out,unsigned *frames,unsigned limit){
    if(s&&s->mp3_open_pending)return WAV_RANGE;
    if(!s||!s->live||!raw||!out||!frames||s->frames>s->info.frames)return WAV_RANGE;
    seek_slice_cancel(s);
    uint64_t left=s->info.frames-s->frames;unsigned n=left>256?256:(unsigned)left;if(n>limit)n=limit;*frames=0;
    if(!n)return WAV_OK;
    if(s->hires_cache_only&&s->flac&&!myy_wav_hires_ready(s,n))return WAV_IO;
#if MYY_MP3_PLAYER
    if(s->mp3){
        if(mp3_owner!=s||s->mp3_warmup||s->frames<s->mp3_preroll_min)return WAV_RANGE;
        unsigned done=0;
        while(done<n){
            if(s->frame_pos==s->frame_count){
                uint64_t off=mp3.pos;
                mp3_header h;wav_result e=mp3_read_frame(&mp3,read_at,s,mp3_buf,&h);
                if(e)return e;
                if(s->mp3_fast&&!s->mp3_indexed&&off==mp3_offsets.pos){
                    if(mp3_offsets.count%MYY_MP3_INDEX_STRIDE==0){if(mp3_offsets.used>=MYY_MP3_INDEX_CAP)return WAV_RANGE;mp3_offsets.offsets[mp3_offsets.used++]=(uint32_t)off;}
                    mp3_offsets.count++;mp3_offsets.pos=mp3.pos;
                }
                e=mp3_decoder_frame(mp3_buf,&h,&mp3_samples);if(e)return e;
                s->frame_count=h.samples;s->frame_pos=0;s->mp3_blocks++;
                if(s->mp3_estimated){
                    uint64_t end=s->frames+done+h.samples;
                    if(mp3.pos==mp3.end){s->info.frames=end;s->mp3_estimated=false;}
                    else if(end>=s->info.frames)s->info.frames=end+16u*h.samples;
                    s->info.bytes=s->info.frames*s->info.align;
                    if(n>s->info.frames-s->frames)n=(unsigned)(s->info.frames-s->frames);
                }
            }
            unsigned take=s->frame_count-s->frame_pos;if(take>n-done)take=n-done;
            if(!mp3_pack24(mp3_samples+s->frame_pos*s->info.channels,take,s->info.channels,raw+done*s->info.align,out+done*2u))return WAV_FORMAT;
            s->frame_pos+=take;done+=take;
        }
        if(s->frames+n==s->info.frames&&(mp3.pos!=mp3.end||s->frame_pos!=s->frame_count))return WAV_FORMAT;
        s->frames+=n;*frames=n;return WAV_OK;
    }
#endif
    if(s->flac){
        if(flac_owner!=s)return WAV_RANGE;
        wav_result pending=prime_finish_demand(s);if(pending)return pending;
        unsigned done=0,b=s->info.bits/8u;
        while(done<n){
            bool tail=s->flac_tail_pos<s->flac_tail_count;
            if(!tail&&s->frame_pos==s->frame_count){
                wav_result e=flac_decode_next(s);
                if(e)return e;
            }
            unsigned pos=tail?s->flac_tail_pos:s->frame_pos;
            unsigned take=(tail?s->flac_tail_count:s->frame_count)-pos;if(take>n-done)take=n-done;
            const int32_t *left=tail?prime_tail[0]:decoder.sample[0],*right=tail?prime_tail[1]:decoder.sample[1];
            /* Pack raw little-endian samples and I2S slots in one pass. */
            bool profile_pack=s->hires_cache_only||s->boot_perf_profile;
            uint32_t pack_start=profile_pack?frame_cycles():0;
            uint8_t *p=raw+done*s->info.align;
            if(b==4u && s->info.channels==2u){
                /* Raw PCM and slots are identical on the little-endian S31.
                 * Word stores to slots, then alignment-safe bulk copy to raw. */
                uint32_t *dst=out+2u*done;
                for(unsigned i=0;i<take;i++){
                    dst[2u*i]=(uint32_t)left[pos+i];
                    dst[2u*i+1u]=(uint32_t)right[pos+i];
                }
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
                memcpy(p,dst,take*8u);
#else
                for(unsigned i=0;i<take*2u;i++)for(unsigned j=0;j<4u;j++)*p++=(uint8_t)(dst[i]>>(8u*j));
#endif
            }else for(unsigned i=0;i<take;i++){
                uint32_t l=(uint32_t)left[pos+i],r=(uint32_t)right[pos+i];
                *p++=(uint8_t)l;*p++=(uint8_t)(l>>8);if(b>=3)*p++=(uint8_t)(l>>16);if(b==4)*p++=(uint8_t)(l>>24);
                if(s->info.channels==2){*p++=(uint8_t)r;*p++=(uint8_t)(r>>8);if(b>=3)*p++=(uint8_t)(r>>16);if(b==4)*p++=(uint8_t)(r>>24);}
                out[2u*(done+i)]=l<<(32u-s->info.bits);out[2u*(done+i)+1u]=r<<(32u-s->info.bits);
            }
            if(profile_pack){uint32_t dt=frame_cycles()-pack_start;s->flac_pack_cycles+=dt;s->flac_pack_slices++;if(dt>s->flac_pack_max)s->flac_pack_max=dt;}
            if(tail)s->flac_tail_pos+=take;else s->frame_pos+=take;
            done+=take;
        }
        if(decoder.md5_present&&s->flac_md5_status!=4u){
            bool profile_hash=s->hires_cache_only||s->boot_perf_profile;
            uint32_t hash_start=profile_hash?frame_cycles():0;
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            /* 32-bit stereo slots are byte-identical to raw PCM. Hash the
             * naturally aligned words, including when raw is unaligned. */
            const uint8_t *hash_pcm=(b==4u&&s->info.channels==2u)?(const uint8_t *)out:raw;
#else
            const uint8_t *hash_pcm=raw;
#endif
            if(!hash_submit(hash_pcm,n*s->info.align,s->hires_cache_only&&b==4u)){s->flac_md5_status=3u;return WAV_IO;}
            if(profile_hash){uint32_t dt=frame_cycles()-hash_start;s->flac_hash_cycles+=dt;s->flac_hash_slices++;if(dt>s->flac_hash_max)s->flac_hash_max=dt;}
            if(s->frames+n==s->info.frames){uint8_t digest[16];if(!hash_drain()){s->flac_md5_status=3u;return WAV_IO;}flac_md5_final(&stream_md5,digest);
                for(unsigned j=0;j<16;j++)if(digest[j]!=decoder.md5[j]){s->flac_md5_status=3;s->flac_error_stage=7;return WAV_FORMAT;}
                s->flac_md5_status=2;
            }
        }
        s->frames+=n;*frames=n;return WAV_OK;
    }
    if(s->dsd){
        unsigned dec=dsd_state.decim_bytes,ch=dsd_state.channels;
        uint8_t *rp=raw;
        if(!dsd_state.is_dff){
            unsigned spb=dsd_state.block_size/dec;
            for(unsigned i=0;i<n;i++){
                uint64_t pos=dsd_state.pos_sample+i;
                uint64_t blk=pos/spb;unsigned boff=(unsigned)(pos%spb)*dec;
                if(!dsd_state.blk_valid||dsd_state.cached_blk!=blk){
                    uint64_t foff=dsd_state.data_off+blk*(uint64_t)ch*dsd_state.block_size;
                    if(!read_at(s,foff,dsd_blk[0],dsd_state.block_size))return WAV_IO;
                    if(ch==2u&&!read_at(s,foff+dsd_state.block_size,dsd_blk[1],dsd_state.block_size))return WAV_IO;
                    dsd_state.cached_blk=blk;dsd_state.blk_valid=true;
                }
                int32_t l=dsd_fir_step(dsd_state.hist[0],dsd_blk[0]+boff,dec,dsd_state.lsb_first);
                int32_t r=ch==2u?dsd_fir_step(dsd_state.hist[1],dsd_blk[1]+boff,dec,dsd_state.lsb_first):l;
                out[2u*i]=(uint32_t)l;out[2u*i+1u]=(uint32_t)r;
                uint32_t lu=(uint32_t)l>>8,ru=(uint32_t)r>>8;
                *rp++=(uint8_t)lu;*rp++=(uint8_t)(lu>>8);*rp++=(uint8_t)(lu>>16);
                *rp++=(uint8_t)ru;*rp++=(uint8_t)(ru>>8);*rp++=(uint8_t)(ru>>16);
            }
        }else{
            unsigned need=n*ch*dec;
            uint64_t foff=dsd_state.data_off+dsd_state.pos_sample*(uint64_t)ch*dec;
            if(!read_at(s,foff,dsd_dff_buf,need))return WAV_IO;
            const uint8_t *sp=dsd_dff_buf;
            for(unsigned i=0;i<n;i++){
                uint8_t lb[8],rb[8];
                if(ch==2u){for(unsigned k=0;k<dec;k++){lb[k]=sp[2u*k];rb[k]=sp[2u*k+1u];}sp+=2u*dec;}
                else{for(unsigned k=0;k<dec;k++)lb[k]=sp[k];sp+=dec;}
                int32_t l=dsd_fir_step(dsd_state.hist[0],lb,dec,false);
                int32_t r=ch==2u?dsd_fir_step(dsd_state.hist[1],rb,dec,false):l;
                out[2u*i]=(uint32_t)l;out[2u*i+1u]=(uint32_t)r;
                uint32_t lu=(uint32_t)l>>8,ru=(uint32_t)r>>8;
                *rp++=(uint8_t)lu;*rp++=(uint8_t)(lu>>8);*rp++=(uint8_t)(lu>>16);
                *rp++=(uint8_t)ru;*rp++=(uint8_t)(ru>>8);*rp++=(uint8_t)(ru>>16);
            }
        }
        dsd_state.pos_sample+=n;s->frames+=n;*frames=n;return WAV_OK;
    }
    unsigned got=0,bytes=n*s->info.align;
    if(s->hires_cache_only){
        if(!st_hires_read(s->service,s->handle,raw,bytes))return WAV_IO;
        got=bytes;
    }else if(st_read(s->service,s->handle,raw,bytes,&got)||got!=bytes)return WAV_IO;
    if(!wav_unpack(&s->info,raw,n,out))return WAV_FORMAT;
    s->frames+=n;*frames=n;return WAV_OK;
}
wav_result myy_wav_read(myy_wav_source *s,uint8_t *raw,uint32_t *out,unsigned *frames){return myy_wav_read_limit(s,raw,out,frames,256u);}
wav_result myy_wav_seek_pcm(myy_wav_source *s,uint64_t frame){
    if(!s||!s->live||s->flac||s->mp3||!s->info.align||frame>=s->info.frames)return WAV_RANGE;
    if(s->dsd){dsd_state.pos_sample=frame;dsd_reset_hist(&dsd_state);s->frames=frame;return WAV_OK;}
    if(st_seek(s->service,s->handle,s->info.offset+frame*s->info.align))return WAV_IO;
    s->frames=frame;return WAV_OK;
}
wav_result myy_wav_discard_frame(myy_wav_source *s,uint64_t target,uint8_t *scratch){
    if(s&&s->mp3_open_pending)return WAV_RANGE;
    if(!s||!s->live||!scratch||target<s->frames||target>=s->info.frames)return WAV_RANGE;
    early_cancel(s);prime_cancel(s);seek_slice_cancel(s);
    if(target==s->frames)return WAV_OK;
#if MYY_MP3_PLAYER
    if(s->mp3){
        if(mp3_owner!=s)return WAV_RANGE;
        if(s->mp3_warmup){
            mp3_header h;wav_result e=mp3_read_frame(&mp3,read_at,s,mp3_buf,&h);if(e)return e;
            e=mp3_decoder_frame(mp3_buf,&h,0);if(e)return e;
            if(target-s->frames<h.samples)return WAV_RANGE;
            s->frames+=h.samples;s->mp3_blocks++;s->mp3_warmup--;return WAV_OK;
        }
        if(s->frame_pos==s->frame_count){
            mp3_header h;wav_result e=mp3_read_frame(&mp3,read_at,s,mp3_buf,&h);if(e)return e;
            e=mp3_decoder_frame(mp3_buf,&h,&mp3_samples);if(e)return e;
            s->frame_count=h.samples;s->frame_pos=0;s->mp3_blocks++;
        }
        unsigned take=s->frame_count-s->frame_pos;
        if(take>target-s->frames)take=(unsigned)(target-s->frames);
        s->frame_pos+=take;s->frames+=take;return WAV_OK;
    }
#endif
    if(s->flac){
        if(flac_owner!=s)return WAV_RANGE;
        bool tail=s->flac_tail_pos<s->flac_tail_count;
        if(!tail&&s->frame_pos==s->frame_count){
            wav_result e=flac_decode_next(s);if(e)return e;
        }
        unsigned pos=tail?s->flac_tail_pos:s->frame_pos;
        unsigned take=(tail?s->flac_tail_count:s->frame_count)-pos;
        if(take>target-s->frames)take=(unsigned)(target-s->frames);
        /* Preserve full-file MD5 but never generate discarded I2S slots.
         * scratch is the existing 256*8-byte PCM input buffer. */
        if(decoder.md5_present&&s->flac_md5_status!=4u){
            unsigned b=s->info.bits/8u;
            for(unsigned done=0;done<take;){
                unsigned n=take-done;if(n>256u)n=256u;uint8_t *p=scratch;
                for(unsigned i=0;i<n;i++)for(unsigned c=0;c<s->info.channels;c++){
                    uint32_t v=(uint32_t)(tail?prime_tail[c]:decoder.sample[c])[pos+done+i];
                    *p++=(uint8_t)v;*p++=(uint8_t)(v>>8);if(b>=3)*p++=(uint8_t)(v>>16);if(b==4)*p++=(uint8_t)(v>>24);
                }
                if(!hash_drain()){s->flac_md5_status=3u;return WAV_IO;}flac_md5_update(&stream_md5,scratch,n*s->info.align);done+=n;
            }
        }
        if(tail)s->flac_tail_pos+=take;else s->frame_pos+=take;
        s->frames+=take;return WAV_OK;
    }
    return WAV_RANGE;
}
wav_result myy_wav_discard_frame_step(myy_wav_source *s,uint64_t target,uint8_t *scratch){
    if(!s||!s->live||!scratch||target<=s->frames||target>=s->info.frames||!s->flac||s->hires_cache_only||flac_owner!=s||
       s->flac_tail_pos!=s->flac_tail_count||s->frame_pos!=s->frame_count)return myy_wav_discard_frame(s,target,scratch);
    early_cancel(s);prime_cancel(s);
    if(!s->flac_slice_pending){prime_checkpoint=decoder;seek_slice=(flac_slice){0};seek_slice_cycles=0;seek_last_cycles=UINT32_MAX;s->flac_slice_pending=true;}
    unsigned n=0;bool done=false;uint32_t start=frame_cycles();
    /* Seek runs with output stopped. Increase work only after a short
     * prior slice, preserving the original budget after a slow refill. */
    unsigned budget=seek_last_cycles<=320000u?512u:256u;
    wav_result e=flac_frame_step(&decoder,&seek_slice,budget,&n,&done);
    uint32_t dt=frame_cycles()-start;seek_slice_cycles+=dt;seek_last_cycles=dt;s->flac_slice_steps++;
    if(dt>s->flac_slice_max_cycles)s->flac_slice_max_cycles=dt;
    if(e){s->flac_slice_pending=false;flac_diag(s);return e;}
    if(!done)return WAV_OK;
    s->flac_slice_pending=false;if(!n)return WAV_FORMAT;
    s->flac_total_cycles+=seek_slice_cycles;if(seek_slice_cycles>s->flac_max_cycles)s->flac_max_cycles=seek_slice_cycles;
    flac_diag(s);s->frame_count=n;s->frame_pos=0;s->flac_blocks++;
    return myy_wav_discard_frame(s,target,scratch);
}

#if MYY_MP3_PLAYER
static bool mp3_cache_read(void *p,uint64_t off,uint8_t *buf,unsigned n){
    myy_wav_source *s=p;
    return cache_read_split(s,off,buf,n);
}
#endif
bool myy_wav_index_cached(myy_wav_source *s){
#if MYY_MP3_PLAYER
    if(!s||!s->live||!s->mp3_fast||mp3_owner!=s||s->mp3_indexed||s->mp3_indexing||s->mp3_cache_disabled||!s->service||(s->mp3_cache_at==mp3.pos&&s->mp3_cache_gen==s->service->cache_generation))return false;
    /* One bounded cache-only scan per safe point. After progress, allow a
     * further scan even within the same decoded frame; after a miss, wait
     * for playback to advance or a new cache generation. No backend I/O or live cursor movement. */
    s->mp3_cache_at=mp3.pos;s->mp3_cache_gen=s->service->cache_generation;
    mp3_stream trial=mp3;mp3_scan_stats stats={0};bool done=false;
    wav_result e=mp3_index_step(&trial,mp3_cache_read,s,&mp3_offsets,mp3_scan_window,4096u,&stats,&done);
    if(e==WAV_IO&&!stats.headers){
        /* Cache-only retry on a short resident span, never demand SD I/O. */
        e=mp3_index_step(&trial,mp3_cache_read,s,&mp3_offsets,mp3_scan_window,512u,&stats,&done);
    }
    if(e==WAV_IO&&!stats.headers)e=mp3_index_step(&trial,mp3_cache_read,s,&mp3_offsets,mp3_scan_window,4u,&stats,&done);
    s->mp3_cache_headers+=stats.headers;
    if(stats.headers&&!e&&!done)s->mp3_cache_at=UINT64_MAX;
    if(e){if(e!=WAV_IO)s->mp3_cache_disabled=true;return false;}
    if(!done)return false;
    if(!trial.count||trial.end<mp3.pos||(uint64_t)trial.count*1152u<s->frames){s->mp3_cache_disabled=true;return false;}
    mp3.count=trial.count;mp3.end=trial.end;s->mp3_indexed=true;s->mp3_estimated=false;
    s->info.frames=(uint64_t)mp3.count*1152u;s->info.bytes=s->info.frames*s->info.align;
    return true;
#else
    (void)s;return false;
#endif
}
wav_result myy_wav_seek_index(myy_wav_source *s,unsigned permille,uint64_t *target){
    if(s&&s->mp3_open_pending)return WAV_RANGE;
    if(!s||!s->live||!target||permille>1000u)return WAV_RANGE;
    early_cancel(s);prime_cancel(s);seek_slice_cancel(s);
#if MYY_MP3_PLAYER
    if(s->mp3&&s->mp3_fast){
        if(mp3_owner!=s)return WAV_RANGE;
        if(!permille&&!s->mp3_indexed){
            /* Restart requires no header index. Keep any known prefix for
             * subsequent seeks, but abandon the in-progress scan. */
            s->mp3_indexing=false;mp3_decoder_reset();mp3.pos=mp3.start;s->frames=0;s->frame_pos=s->frame_count=s->mp3_warmup=0;s->mp3_preroll_min=0;*target=0;return WAV_OK;
        }
        /* Index only as far as needed for an intermediate seek based on
         * the displayed duration. Every checkpoint still comes from a
         * verified sequential MPEG header scan. A request for the last
         * sample (or an active trim plan) requires exact physical EOF.
         * A retarget during indexing may use a previously verified prefix. */
        uint64_t shown=myy_wav_target(s,permille);
        bool exact_end=permille==1000u||s->trim_active;
        bool covered=!exact_end&&shown/1152u<mp3_offsets.count;
        if(!s->mp3_indexed&&!covered){
            mp3_scan_stats stats;bool done=false;
            wav_result e=mp3_index_step(&mp3,mp3_scan_read,s,&mp3_offsets,mp3_scan_window,sizeof(mp3_scan_window),&stats,&done);if(e)return e;
            s->mp3_index_reads+=stats.reads;s->mp3_index_headers+=stats.headers;
            if(done){
                s->mp3_indexed=true;s->mp3_estimated=false;
                s->info.frames=(uint64_t)mp3.count*1152u;s->info.bytes=s->info.frames*s->info.align;
            }else if(exact_end||shown/1152u>=mp3_offsets.count){
                s->mp3_indexing=true;return WAV_OK;
            }
        }
        s->mp3_indexing=false;
        *target=myy_wav_target(s,permille);
        /* Start at a sparse boundary at least 32 MPEG frames before target.
         * This rebuilds the reservoir and synthesis history, without decoding
         * the entire prefix. Small forward movements reuse the live decoder. */
        unsigned frame=(unsigned)(*target/1152u);
        unsigned checkpoint=frame>=32u?(frame-32u)/MYY_MP3_INDEX_STRIDE:0u;
        uint64_t base=(uint64_t)checkpoint*MYY_MP3_INDEX_STRIDE*1152u;
        if(*target>=s->frames&&s->frames>=base&&*target>=s->mp3_preroll_min)return WAV_OK;
        if(checkpoint>=mp3_offsets.used)return WAV_FORMAT;
        mp3_decoder_reset();mp3.pos=mp3_offsets.offsets[checkpoint];s->frames=base;s->frame_count=s->frame_pos=0;
        /* Consume only potentially reservoir-starved first frames of a random
         * entry. All later frames must pass normal strict decode. At least
         * 8 ordinary preroll frames remain before the target. */
        s->mp3_warmup=checkpoint?24u:0u;
        s->mp3_preroll_min=checkpoint?base+32u*1152u:0u;
        return WAV_OK;
    }
#endif
    if(s->flac){
        if(flac_owner!=s)return WAV_RANGE;
        /* Short forward seeks are cheaper with the live frame. */
        if(*target>=s->frames&&*target-s->frames<=decoder.max_block)return WAV_OK;
        unsigned n=0;wav_result e=flac_seek_point(&decoder,*target,&n);
        if(!e&&*target>=decoder.decoded&&*target-decoder.decoded>8u*(uint64_t)decoder.max_block){
            /* Sparse seektable: refine only after its verified frame. A no-hit
             * keeps the original PCM; a false sync is rolled back by verifying
             * the original table frame again. Never trust a header alone. */
            wav_result refined=flac_seek_probe_after(&decoder,*target,&n,flac_seek_window,sizeof flac_seek_window);
            if(refined==WAV_FORMAT)e=flac_seek_point(&decoder,*target,&n);
            else if(refined!=WAV_RANGE)e=refined;
        }else if(e==WAV_RANGE){
            /* Probe needs verified blocking strategy. Cold resume used to
             * return RANGE without probing, then decode the entire prefix.
             * Retain frame zero for exact sequential fallback. */
            if(!decoder.frame_count){
                e=flac_decode_next(s);if(e)return e;
            }
            e=flac_seek_probe(&decoder,*target,&n,flac_seek_window,sizeof flac_seek_window);
        }
        if(e==WAV_RANGE)return WAV_OK;
        if(e==WAV_FORMAT){
            /* Bad seek metadata or a false sync must not publish PCM. Reset
             * the source and let the existing exact preroll verify the file. */
            e=source_flac_open(s,decoder.size);if(e)return e;
            flac_player_policy(s);flac_diag(s);s->flac_tail_pos=s->flac_tail_count=0;s->flac_prime_tried=s->flac_early_tried=false;
            s->frames=0;s->frame_pos=s->frame_count=0;if(!hash_drain()){s->flac_md5_status=3u;return WAV_IO;}flac_md5_init(&stream_md5);s->flac_md5_status=decoder.md5_present?1u:0u;
#if MYY_FLAC_FAST_SRAM
            if(s->flac_fast&&!flac_set_planes(&decoder,fast_samples[0],fast_samples[1],FLAC_FAST_BLOCK))return WAV_FORMAT;
#endif
            return WAV_OK;
        }
        flac_diag(s);if(e)return e;
        s->flac_tail_pos=s->flac_tail_count=0;s->flac_prime_tried=s->flac_early_tried=false;
        s->frame_count=n;s->frame_pos=0;s->frames=decoder.decoded-n;s->flac_blocks++;
        if(decoder.md5_present)s->flac_md5_status=4u; /* cannot claim whole-file MD5 after a jump */
    }
    return WAV_OK;
}
void myy_wav_close(myy_wav_source *s){if(s&&s->live){
early_cancel(s);prime_cancel(s);s->mp3_open_pending=false;s->flac_slice_pending=false;
myy_wav_hires_end(s);
#if MYY_FLAC_CONTINUOUS
if(stage_service==s->service&&stage_owner==s->handle)myy_flac_successor_cancel();
#endif
#if MYY_MP3_PLAYER && MYY_NORMAL_PLAYER
 if(mp3_owner==s)mp3_remember_index(s);
#endif
 file_window.count=0;(void)st_close(s->service,s->handle);s->live=false;if(flac_owner==s){
#ifdef ESP_PLATFORM
 bool hash_ok=hash_drain();if(!hash_ok)s->flac_md5_status=3u;
#if MYY_NORMAL_PLAYER
 if(s->info.bits==32u||!hash_ok||hash_recovered)esp_rom_printf("MYYK MD5 CORE1 SUBMITTED=%u FALLBACK=%u DRAIN=%s HELP=%u RECOVER=%u\n",hash_submitted,hash_fallback,hash_ok?"PASS":"TIMEOUT",hash_helped,hash_recovered);
 hash_submitted=hash_fallback=hash_helped=hash_recovered=0;
#endif
 live_wide_release();
#endif
 flac_owner=0;}
#if MYY_MP3_PLAYER
if(mp3_owner==s)mp3_owner=0;
#endif
}}

#ifndef ESP_PLATFORM
/* The reference fixture has four 16-frame stereo blocks, alternating
 * INT32_MIN/MAX and MAX/MIN, one for each FLAC stereo assignment. */
#include "flac_wide_fixture.h"
static bool source_wide_fixture_read(void *ctx,uint64_t off,uint8_t *out,unsigned n){
    if(off>sizeof(wide_fixture)||n>sizeof(wide_fixture)-off)return false;
    for(unsigned i=0;i<n;i++)out[i]=wide_fixture[off+i]^(ctx&&off+i==sizeof(wide_fixture)-1u?1u:0u);
    return true;
}
static bool source_wide_fixture_case(myy_wav_source *s,uint32_t *words,unsigned mode){
    *s=(myy_wav_source){.live=true,.flac=true};
    if(flac_open_wide(&decoder,source_wide_fixture_read,mode==2u?s:0,sizeof(wide_fixture),frame_samples[0],frame_samples[1],wide_side_samples,FLAC_BLOCK_MAX,&s->info))return false;
    if(s->info.bits!=32u||s->info.frames!=64u||s->info.align!=8u||!decoder.md5_present)return false;
    hash_drain();flac_md5_init(&stream_md5);s->flac_md5_status=1u;s->flac_max_block=decoder.max_block;
    flac_owner=s;static FLAC_EXT uint8_t raw[256u*8u]; /* boot-only, avoid large stack scratch */
    uint32_t packed[26];unsigned pos=0;
    if(mode==1u){
        for(unsigned steps=0;s->frames<17u;steps++)if(steps>=128u||myy_wav_discard_frame_step(s,17u,raw))return false;
        pos=17u;
    }
    while(pos<64u){
        unsigned got=0,limit=mode==2u?1u:13u;
        wav_result e=myy_wav_read_limit(s,raw,packed,&got,limit);
        if(mode==2u&&pos==48u)return e==WAV_FORMAT&&!got&&s->frames==48u&&s->flac_error_stage==4u;
        if(e||!got||got>limit||s->frames!=pos+got)return false;
        for(unsigned i=0;i<got;i++)for(unsigned c=0;c<2u;c++){
            unsigned index=2u*(pos+i)+c;
            uint32_t expected=(((pos+i)/16u)&1u)^c?0x7fffffffu:0x80000000u;
            if(packed[2u*i+c]!=expected)return false;
            for(unsigned j=0;j<4u;j++)if(raw[8u*i+4u*c+j]!=(uint8_t)(expected>>(8u*j)))return false;
            if(mode==0u)words[index]=packed[2u*i+c];
        }
        pos+=got;
    }
    return mode!=2u&&s->flac_md5_status==2u;
}
bool myy_wav_flac32_source_qualify(uint32_t *words,unsigned cap){
    if(flac_owner||!words||cap<128u||!wide_decoder_qualified)return false;
    wide_source_verified=wide_source_authorized=false;
    myy_wav_source fixture={0};bool ok=true;
    for(unsigned mode=0;mode<3u;mode++){
        ok=source_wide_fixture_case(&fixture,words,mode);
        flac_owner=0;seek_slice.stage=0;
        for(unsigned i=0;i<sizeof(decoder);i++)((uint8_t *)&decoder)[i]=0;
        if(!ok)break;
    }
    return wide_source_verified=ok;
}
/* Physical DMA qualification is supplied only by the stopped/muted I2S
 * boot probe. This authorizes parser access, NOT analog output. */
#endif
/* Card-backed diagnostic is admitted by hardware only; decoder integrity is
 * established by frame CRC and full-stream MD5 on the actual file. */
void myy_wav_flac32_card_authorize(bool hardware_ok){
    if(!flac_owner)wide_source_authorized=hardware_ok;
}
#ifndef ESP_PLATFORM
void myy_wav_flac32_source_authorize(bool dma_ok){
    if(!flac_owner)wide_source_authorized=wide_decoder_qualified&&wide_source_verified&&dma_ok;
}
#endif
