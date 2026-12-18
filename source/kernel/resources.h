#ifndef MYY_RESOURCES_H
#define MYY_RESOURCES_H
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>
#define NK_POOL_MAX 128u
#define NK_PCM_MAX 128u
/* Single serialized owner; board port supplies real region/capabilities. */
typedef enum { NK_MEM_INTERNAL, NK_MEM_PSRAM } nk_mem_region;
typedef enum { NK_AUDIO_POOL, NK_GRAPHICS_POOL, NK_SERVICE_POOL } nk_owner;
typedef struct {uint32_t slot, generation;} nk_handle;
typedef struct {
 uint8_t *base; size_t block, align; uint32_t count, used, peak, failures;
 nk_mem_region region; nk_owner owner;
 uint32_t generation[NK_POOL_MAX]; uint8_t live[NK_POOL_MAX];
} nk_pool;
int nk_pool_init(nk_pool*,void*,size_t,size_t,size_t,nk_mem_region,nk_owner);
int nk_pool_take(nk_pool*,nk_handle*,void**);
void *nk_pool_ptr(nk_pool*,nk_handle);
int nk_pool_put(nk_pool*,nk_handle);
/* Single producer/consumer, each holds one lease. Reset only when quiescent.
 * Signed 32-bit stereo containers; one format per ring. No PCM arithmetic. */
typedef struct {
 int32_t *samples; uint32_t rate, slots, block_frames;
 _Alignas(64) _Atomic uint32_t head;
 _Alignas(64) _Atomic uint32_t tail;
 uint32_t frames[NK_PCM_MAX]; uint8_t writing, reading;
} nk_pcm;
int nk_pcm_init(nk_pcm*,void*,size_t,uint32_t,uint32_t,uint32_t);
int32_t *nk_pcm_write_begin(nk_pcm*);
int nk_pcm_write_end(nk_pcm*,uint32_t);
void nk_pcm_write_cancel(nk_pcm*);
const int32_t *nk_pcm_read_begin(nk_pcm*,uint32_t*);
int nk_pcm_read_end(nk_pcm*);
/* Consumer only: published frames including outstanding read lease. */
uint32_t nk_pcm_ready_frames(nk_pcm*);
uint32_t nk_pcm_ready_us(nk_pcm*);
/* Software admission gate, not a physical DMA driver. Serialized owner.
 * cost_us must be measured worst-case; transfer cannot be preempted.
 * sync callback must implement board-specific cache operations/barriers. */
typedef enum { NK_DMA_TX, NK_DMA_RX } nk_dma_dir;
typedef int (*nk_dma_sync)(void*,size_t,nk_dma_dir,int,void*);
typedef struct {
 nk_pool *pool; nk_handle handle; size_t bytes; nk_dma_dir dir;
 uint32_t ticket, denied, completed; uint8_t busy, fault;
 nk_dma_sync sync; void *ctx;
} nk_dma_gate;
void nk_dma_init(nk_dma_gate*,nk_dma_sync,void*);
int nk_dma_begin(nk_dma_gate*,nk_pool*,nk_handle,size_t,nk_dma_dir,uint32_t,uint32_t,uint32_t,uint32_t*);
/* hardware_idle must come from verified port. Failed sync retains ownership. */
int nk_dma_end(nk_dma_gate*,uint32_t,int hardware_idle);
#endif
