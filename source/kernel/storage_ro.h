#ifndef MYY_STORAGE_RO_H
#define MYY_STORAGE_RO_H
#include "fs_ro.h"
#define ST_LINES 4u
#define ST_LINE_BYTES 16384u
#define ST_HANDLES 4u
#define ST_PRIME_LINES 2u
#define ST_AHEAD_NORMAL_LINES 2u
#define ST_HIRES_LINES 8u
#define ST_HIRES_RUNS 128u
#define ST_HIRES_MAX_CLUSTERS 262144u
#define ST_AHEAD_LINES (ST_AHEAD_NORMAL_LINES+ST_HIRES_LINES)
#define ST_WINDOW_BYTES 4096u
#define ST_SEEK_POINTS 16u
#define ST_SEEK_STRIDE 32u
/* Owner-core foreground only; no ISR calls, no concurrent access. Buffers are
 * CPU-accessed (PSRAM permitted); backend uses a separate DMA bounce. */
typedef bool (*st_read_blocks)(void *,uint64_t,unsigned,uint8_t *);
typedef struct {uint64_t base;unsigned count;bool valid;} st_line;
/* Checkpoints retain the original FAT cycle detector state, not just an LBA. */
typedef struct {uint64_t index;uint32_t cluster,anchor,power,span;} st_seek_point;
typedef struct {fs_file file;uint32_t gen;bool live;unsigned seek_used;st_seek_point seek[ST_SEEK_POINTS];} st_slot;
typedef struct {fs_volume volume;void *ctx;st_read_blocks read;uint8_t *cache;uint64_t sectors;unsigned blocks,commands,hits,misses,seek_reuses;uint8_t recent[ST_LINES];bool online,fault;st_line line[ST_LINES];st_slot slot[ST_HANDLES];uint8_t *prime_cache;st_line prime[ST_PRIME_LINES];unsigned prime_reads,prime_hits,window_hits,window_fills,window_demands;uint8_t *ahead_cache;st_line ahead[ST_AHEAD_LINES];unsigned ahead_hits,cache_generation;uint64_t mount_token;
    /* Private speculative FAT cursor, reset on remount. */
    fs_file candidate;
    uint64_t missing_lba,missing_off;
    bool missing,fat_valid;
    uint64_t fat_lba;
    uint8_t fat_sector[512];
    /* One current-source, generation-bound map; no FAT traversal during playback. */
    uint32_t hires_owner;unsigned hires_runs;fs_run hires_map[ST_HIRES_RUNS];
} st_service;
/* Absolute logical file window; one owner, no allocation or extra speculative disk I/O. */
typedef struct {st_service *owner;uint32_t handle;uint64_t off;unsigned count;uint8_t data[ST_WINDOW_BYTES];} st_window;
enum {ST_PRIME_SKIP,ST_PRIME_SAME,ST_PRIME_CACHED,ST_PRIME_READ,ST_PRIME_FAIL};
/* Zero-initialize once. Mount invalidates all handles; generations persist. */
fs_result st_mount(st_service *,void *,uint64_t,st_read_blocks,uint8_t *,unsigned);
void st_offline(st_service *);
/* Caller supplies ST_PRIME_LINES * ST_LINE_BYTES bytes, owner-core idle only. */
void st_prime_attach(st_service *,uint8_t *);
unsigned st_prime_entry(st_service *,unsigned,const fs_entry *);
bool st_window_read(st_service *,uint32_t,st_window *,uint64_t,uint8_t *,unsigned);
/* Separate physical read-ahead windows. Plans never perform disk I/O or mutate a file cursor. */
void st_ahead_attach(st_service *,uint8_t *);
bool st_ahead_plan_file(st_service *,uint32_t,uint64_t *,unsigned *);
bool st_ahead_plan_entry(st_service *,const fs_entry *,uint64_t *,unsigned *);
bool st_ahead_plan_entry_at(st_service *,const fs_entry *,uint64_t,uint64_t *,unsigned *);
/* Idle-only preparation may read FAT metadata. No backend calls from
 * supported/plan/ready/read. */
fs_result st_hires_prepare(st_service *,uint32_t);
bool st_hires_supported(st_service *,uint32_t);
bool st_hires_plan(st_service *,uint32_t,unsigned *,uint64_t *,unsigned *);
bool st_hires_ready(st_service *,uint32_t,unsigned);
bool st_hires_read(st_service *,uint32_t,uint8_t *,unsigned);
bool st_ahead_copy(st_service *,uint64_t,unsigned,uint8_t *);
fs_result st_open(st_service *,const fs_entry *,uint32_t *);
fs_result st_read(st_service *,uint32_t,uint8_t *,unsigned,unsigned *);
fs_result st_seek(st_service *,uint32_t,uint64_t);
/* Speculative read from resident cache only. No hardware I/O or live cursor mutation. */
bool st_read_cached_at(st_service *,uint32_t,uint64_t,uint8_t *,unsigned);
bool st_successor_cached(st_service *,uint32_t,uint64_t,uint8_t *,unsigned);
fs_result st_close(st_service *,uint32_t);
#endif
