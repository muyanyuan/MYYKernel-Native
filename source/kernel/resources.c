#include "resources.h"
static int pow2(size_t v){return v && !(v&(v-1));}
int nk_pool_init(nk_pool*p,void*base,size_t bytes,size_t block,size_t align,nk_mem_region region,nk_owner owner){
 if(!p||!base||!pow2(align)||!block||block%align||(uintptr_t)base%align||bytes<block||bytes/block>NK_POOL_MAX||region>NK_MEM_PSRAM||owner>NK_SERVICE_POOL)return 0;
 *p=(nk_pool){0};p->base=base;p->block=block;p->align=align;p->count=(uint32_t)(bytes/block);p->region=region;p->owner=owner;return 1;
}
int nk_pool_take(nk_pool*p,nk_handle*h,void**ptr){
 if(!p||!h||!ptr)return 0;
 for(uint32_t i=0;i<p->count;i++){
 if(!p->live[i]&&p->generation[i]!=UINT32_MAX){
 p->live[i]=1;p->generation[i]++;p->used++;if(p->used>p->peak)p->peak=p->used;
 *h=(nk_handle){i,p->generation[i]};*ptr=p->base+i*p->block;return 1;
 }
 }
 p->failures++;return 0;
}
void *nk_pool_ptr(nk_pool*p,nk_handle h){
 if(!p||h.slot>=p->count||p->live[h.slot]!=1||p->generation[h.slot]!=h.generation)return 0;
 return p->base+h.slot*p->block;
}
int nk_pool_put(nk_pool*p,nk_handle h){if(!nk_pool_ptr(p,h))return 0;p->live[h.slot]=0;p->used--;return 1;}
int nk_pcm_init(nk_pcm*r,void*mem,size_t bytes,uint32_t rate,uint32_t slots,uint32_t frames){
 if(!r||!mem||(uintptr_t)mem%64||!rate||rate>384000u||slots<2||slots>NK_PCM_MAX||!pow2(slots)||!frames||frames>UINT32_MAX/slots/2u||frames>bytes/8u/slots||frames%8u)return 0;
 r->samples=mem;r->rate=rate;r->slots=slots;r->block_frames=frames;r->writing=r->reading=0;
 atomic_init(&r->head,0);atomic_init(&r->tail,0);return 1;
}
int32_t *nk_pcm_write_begin(nk_pcm*r){
 if(r->writing)return 0;
 uint32_t h=atomic_load_explicit(&r->head,memory_order_relaxed),t=atomic_load_explicit(&r->tail,memory_order_acquire);
 if(h-t>=r->slots)return 0;
 r->writing=1;return r->samples+(size_t)(h&(r->slots-1))*r->block_frames*2;
}
int nk_pcm_write_end(nk_pcm*r,uint32_t frames){
 if(!r->writing||!frames||frames>r->block_frames)return 0;
 uint32_t h=atomic_load_explicit(&r->head,memory_order_relaxed);r->frames[h&(r->slots-1)]=frames;
 atomic_store_explicit(&r->head,h+1,memory_order_release);r->writing=0;return 1;
}
void nk_pcm_write_cancel(nk_pcm*r){r->writing=0;}
const int32_t *nk_pcm_read_begin(nk_pcm*r,uint32_t*frames){
 if(!frames||r->reading)return 0;
 uint32_t t=atomic_load_explicit(&r->tail,memory_order_relaxed),h=atomic_load_explicit(&r->head,memory_order_acquire);
 if(t==h)return 0;
 uint32_t i=t&(r->slots-1);*frames=r->frames[i];r->reading=1;return r->samples+(size_t)i*r->block_frames*2;
}
int nk_pcm_read_end(nk_pcm*r){
 if(!r->reading)return 0;
 uint32_t t=atomic_load_explicit(&r->tail,memory_order_relaxed);
 atomic_store_explicit(&r->tail,t+1,memory_order_release);r->reading=0;return 1;
}
uint32_t nk_pcm_ready_frames(nk_pcm*r){
 uint32_t t=atomic_load_explicit(&r->tail,memory_order_relaxed),h=atomic_load_explicit(&r->head,memory_order_acquire),n=h-t,total=0;
 if(n>r->slots)return 0;
 for(uint32_t i=0;i<n;i++)total+=r->frames[(t+i)&(r->slots-1)];
 return total;
}
uint32_t nk_pcm_ready_us(nk_pcm*r){uint64_t u=(uint64_t)nk_pcm_ready_frames(r)*1000000u/r->rate;return u>UINT32_MAX?UINT32_MAX:(uint32_t)u;}
void nk_dma_init(nk_dma_gate*g,nk_dma_sync sync,void*ctx){*g=(nk_dma_gate){.sync=sync,.ctx=ctx};}
int nk_dma_begin(nk_dma_gate*g,nk_pool*p,nk_handle h,size_t bytes,nk_dma_dir dir,uint32_t slack,uint32_t cost,uint32_t guard,uint32_t*ticket){
 if(!g||!ticket)return 0;
 void *ptr=nk_pool_ptr(p,h);
 if(g->busy||g->fault||g->ticket==UINT32_MAX||!ptr||!bytes||bytes>p->block||!cost||!g->sync||dir>NK_DMA_RX||
    (p->owner!=NK_AUDIO_POOL&&(slack<guard||cost>slack-guard))){g->denied++;return 0;}
 if(!g->sync(ptr,bytes,dir,0,g->ctx)){g->denied++;return 0;}
 p->live[h.slot]=2;g->pool=p;g->handle=h;g->bytes=bytes;g->dir=dir;g->busy=1;*ticket=++g->ticket;return 1;
}
int nk_dma_end(nk_dma_gate*g,uint32_t ticket,int idle){
 if(!g||!g->busy||ticket!=g->ticket||!idle)return 0;
 nk_pool*p=g->pool;nk_handle h=g->handle;
 if(!g->sync(p->base+h.slot*p->block,g->bytes,g->dir,1,g->ctx)){g->fault=1;return 0;}
 p->live[h.slot]=1;g->busy=g->fault=0;g->completed++;return 1;
}
