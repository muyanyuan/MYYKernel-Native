#ifndef MYY_WAV_SOURCE_H
#define MYY_WAV_SOURCE_H
#include "wav_pcm.h"
#include "storage_ro.h"
typedef struct {st_service *service;uint32_t handle;wav_info info;uint64_t frames,mp3_preroll_min;bool live,flac,flac_fast,mp3,mp3_fast,mp3_estimated,mp3_indexed,mp3_indexing,mp3_cache_disabled,flac_indexed,mp3_index_reused,dsd; unsigned flac_md5_status,flac_blocks,flac_max_block,flac_primed_blocks; unsigned flac_prime_attempts,flac_prime_cache_miss,flac_prime_rollback,flac_prime_unsupported,flac_prime_budget,flac_prime_queue; uint32_t flac_prime_max_cycles; uint64_t flac_prime_cycles,flac_prime_last_frame; bool flac_prime_tried; uint32_t flac_max_cycles; uint64_t flac_total_cycles; uint64_t flac_pack_cycles,flac_hash_cycles; uint32_t flac_pack_max,flac_hash_max,flac_pack_slices,flac_hash_slices; unsigned frame_pos,frame_count,flac_tail_pos,flac_tail_count,flac_error_stage; uint64_t flac_trailing_bytes,flac_error_at; unsigned mp3_blocks,mp3_scan_reads,mp3_scan_headers,mp3_warmup,mp3_index_reads,mp3_index_headers,mp3_cache_headers; uint64_t mp3_cache_at; unsigned mp3_cache_gen; unsigned mp3_gapless_count,mp3_gapless_delay,mp3_gapless_padding; uint64_t trim_begin,trim_end; bool trim_active,trim_count_verified,hires_cache_only,boot_perf_profile,mp3_open_pending,flac_slice_pending; unsigned flac_slice_steps,flac_slice_max_cycles; bool flac_wide_pending; unsigned flac_wide_steps,flac_wide_max_cycles; bool flac_prime_pending; unsigned flac_prime_slices,flac_prime_slice_max_cycles,flac_prime_demand,flac_prime_cancelled; bool flac_early_pending,flac_early_tried; unsigned flac_early_count,flac_early_attempts,flac_early_hits,flac_early_misses,flac_early_errors,flac_early_drops,flac_early_steps,flac_early_max_cycles; uint64_t flac_early_last; unsigned flac_early_retry_gen,flac_early_retries,flac_early_short_slices,flac_early_demand; bool flac_early_retry_pending;} myy_wav_source;
/* Raw decoder coordinates remain unchanged; the displayed time and requested
 * permille use only the selected audible range. */
static inline uint64_t myy_wav_begin(const myy_wav_source *s){return s->trim_active?s->trim_begin:0u;}
static inline uint64_t myy_wav_end(const myy_wav_source *s){return s->trim_active?s->trim_end:s->info.frames;}
static inline uint64_t myy_wav_duration_frames(const myy_wav_source *s){return myy_wav_end(s)-myy_wav_begin(s);}
static inline uint64_t myy_wav_target(const myy_wav_source *s,unsigned permille){
    uint64_t n=myy_wav_duration_frames(s);
    if(!n)return 0;
    uint64_t target=n*(permille>1000u?1000u:permille)/1000u;
    return myy_wav_begin(s)+(target<n?target:n-1u);
}
static inline uint64_t myy_wav_audible_position(const myy_wav_source *s,uint64_t raw){
    uint64_t begin=myy_wav_begin(s),end=myy_wav_end(s);
    return raw<=begin?0u:raw>=end?end-begin:raw-begin;
}
/* The old source must be exhausted before any handoff. A FLAC with an
 * outstanding or failed MD5 is never eligible. A verified trimmed MP3 may stop
 * before physical EOF; the discarded tail is deliberately not queued. */
static inline bool myy_source_cross_exhausted(const myy_wav_source *s){
    return s&&s->live&&s->frames==myy_wav_end(s)&&
        (!s->flac||(s->frame_pos==s->frame_count&&s->flac_tail_pos==s->flac_tail_count&&!s->flac_trailing_bytes&&s->flac_md5_status!=1u&&s->flac_md5_status!=3u))&&
        (!s->trim_active|| (s->mp3&&s->mp3_indexed&&s->trim_count_verified&&s->trim_begin<s->trim_end&&s->trim_end<=s->info.frames))&&
        (!s->mp3||s->trim_active||s->frame_pos==s->frame_count);
}
#if MYY_FLAC_CONTINUOUS
void myy_flac_successor_cancel(void);
bool myy_flac_successor_need(const myy_wav_source *,const fs_entry *,uint64_t *);
bool myy_flac_successor_prepare(myy_wav_source *,const fs_entry *,wav_info *,uint8_t *,uint32_t *);
bool myy_flac_successor_take(myy_wav_source *,const fs_entry *,unsigned,const uint8_t *);
#endif
bool myy_wav_flac32_qualify(void);
void myy_wav_flac32_card_authorize(bool hardware_ok);
bool myy_wav_flac32_source_qualify(uint32_t *,unsigned);
void myy_wav_flac32_source_authorize(bool dma_ok);
/* Explicit root marker only; no automatic arbitrary song selection. */
wav_result myy_wav_open(myy_wav_source *,st_service *);
unsigned myy_source_format(const char *);
wav_result myy_wav_open_entry(myy_wav_source *,st_service *,const fs_entry *);
/* Normal PLAYER: return with mp3_open_pending while verifying physical headers.
 * One step reads at most one scan window. No decoder/PCM work until verified. */
wav_result myy_wav_open_entry_deferred(myy_wav_source *,st_service *,const fs_entry *);
wav_result myy_wav_open_step(myy_wav_source *);
/* raw capacity >= 256 * info.align (up to 2048 bytes); out >= 512 words. */
wav_result myy_wav_read(myy_wav_source *,uint8_t *,uint32_t *,unsigned *);
wav_result myy_wav_read_limit(myy_wav_source *,uint8_t *,uint32_t *,unsigned *,unsigned);
wav_result myy_wav_seek_pcm(myy_wav_source *,uint64_t);
#define MYY_HIRES_FLAC_BLOCK_MAX 4608u
#define MYY_HIRES_FLAC_FRAME_MAX 32768u
/* Resident profile. Begin/end with DMA stopped and no SD request pending. */
bool myy_wav_hires_flac_supported(const myy_wav_source *);
bool myy_wav_hires_begin(myy_wav_source *);
bool myy_wav_hires_ready(const myy_wav_source *,unsigned);
/* Cache-only single-frame prime; OK/false means no work (busy planes, EOF,
 * or cache miss). On error the caller must stop playback. PCM cursor unchanged. */
wav_result myy_wav_hires_prime(myy_wav_source *,bool *primed);
/* One bounded wide-frame step; no PCM/MD5 cursor advance until verified. */
wav_result myy_wav_hires_wide_step(myy_wav_source *,unsigned frames,bool *ready);
/* Legacy FLAC cache-only speculation; a miss rolls back decoder state. */
bool myy_wav_legacy_prime(myy_wav_source *s);
/* Private second bank: no PCM publication until verified and old frame exhausted. */
bool myy_wav_early_prime_ready(const myy_wav_source *s);
bool myy_wav_early_prime_step(myy_wav_source *s);
/* Experimental one cache-only cooperative slice. Not used by normal PCM producer. True only on fully verified publication. */
bool myy_wav_legacy_prime_step(myy_wav_source *s);
static inline bool myy_wav_legacy_prime_ready(const myy_wav_source *s){
    return s&&s->info.bits!=32u&&s->flac_tail_pos==s->flac_tail_count&&s->frame_pos<=s->frame_count&&s->frame_count-s->frame_pos<256u&&s->frames<s->info.frames&&s->info.frames-s->frames>s->frame_count-s->frame_pos;
}
void myy_wav_hires_end(myy_wav_source *);
/* Advance at most one compressed frame (or remaining portion), preserving decoder and FLAC MD5. Scratch capacity >= 256*info.align. No I2S slot packing. */
wav_result myy_wav_discard_frame(myy_wav_source *,uint64_t target,uint8_t *scratch);
/* Bounded FLAC preroll step: OK with unchanged cursor only while slice_pending. */
wav_result myy_wav_discard_frame_step(myy_wav_source *,uint64_t,uint8_t *);
/* Indexed seek preparation: call again while mp3_indexing; target updated to exact MP3 duration when complete. */
wav_result myy_wav_seek_index(myy_wav_source *,unsigned permille,uint64_t *target);
/* One bounded cache-only index step. True only when the exact index becomes ready. */
bool myy_wav_index_cached(myy_wav_source *);
void myy_wav_close(myy_wav_source *);
#if MYY_MP3_PLAYER && MYY_MP3_NEXT_PRIME
/* Cache-only temporary handle. 0=miss, 1=one additional frame, 2=partial/full prefix retained. */
unsigned myy_wav_prime_next_mp3(st_service *,const fs_entry *);
/* Advisory only: identity-matched missing file offset and decoded prefix spec. */
bool myy_wav_prime_need(st_service *,const fs_entry *,uint64_t *);
bool myy_wav_prime_spec(st_service *,const fs_entry *,unsigned *,unsigned *,unsigned *);
unsigned myy_wav_prime_hits(void);
unsigned myy_wav_prime_count(void);
#if MYY_MP3_CONTINUOUS
/* A single, cache-only successor transaction. Head is copied to caller storage.
 * Take may only be called at old source EOF; false preserves old ownership. */
bool myy_mp3_successor_prepare(myy_wav_source *,const fs_entry *,wav_info *,uint8_t *,uint32_t *);
bool myy_mp3_successor_take(myy_wav_source *,const fs_entry *,unsigned);
#if MYY_MP3_GAPLESS_TRIM
void myy_mp3_successor_cancel(void);
bool myy_mp3_successor_need(const myy_wav_source *,const fs_entry *,uint64_t *);
#endif
#endif
#endif
#endif
