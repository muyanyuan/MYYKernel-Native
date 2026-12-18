#include "resources.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <sched.h>
#include <limits.h>
static _Alignas(64) unsigned char a[1024],g[1024];
static _Alignas(64) int32_t pcm[64*2048*2];
static nk_pcm ring;
static nk_pool ap,gp;
static nk_dma_gate gate;
static int sync_count, fail_post;
static int sync_cb(void*p,size_t n,nk_dma_dir dir,int post,void*ctx){(void)ctx;(void)dir;assert(p&&n);sync_count++;return !(post&&fail_post);}
static void pools(void){
 nk_handle h[4],x,y;void*p;
 assert(!nk_pool_init(&ap,a+1,1023,256,64,NK_MEM_INTERNAL,NK_AUDIO_POOL));
 assert(nk_pool_init(&ap,a,sizeof(a),256,64,NK_MEM_INTERNAL,NK_AUDIO_POOL));
 assert(nk_pool_init(&gp,g,sizeof(g),256,64,NK_MEM_PSRAM,NK_GRAPHICS_POOL));
 for(int i=0;i<4;i++){assert(nk_pool_take(&gp,&h[i],&p));assert(p==g+i*256);}
 assert(!nk_pool_take(&gp,&x,&p));assert(nk_pool_take(&ap,&x,&p));assert(p==a);
 assert(nk_pool_put(&gp,h[1]));assert(!nk_pool_put(&gp,h[1]));assert(nk_pool_take(&gp,&y,&p));assert(y.slot==h[1].slot&&y.generation!=h[1].generation);assert(!nk_pool_ptr(&gp,h[1]));
 assert(gp.peak==4&&gp.failures==1);assert(nk_pool_put(&gp,y));gp.generation[y.slot]=UINT32_MAX;assert(!nk_pool_take(&gp,&y,&p));
 nk_dma_init(&gate,sync_cb,0);uint32_t ticket=0;
 assert(!nk_dma_begin(&gate,&gp,h[0],256,NK_DMA_TX,500,400,200,&ticket));
 assert(!nk_dma_begin(&gate,&gp,h[0],257,NK_DMA_TX,1000,400,200,&ticket));
 assert(nk_dma_begin(&gate,&gp,h[0],256,NK_DMA_TX,600,400,200,&ticket));
 assert(!nk_pool_put(&gp,h[0])&&!nk_pool_ptr(&gp,h[0]));assert(!nk_dma_begin(&gate,&ap,x,256,NK_DMA_TX,0,100,200,&ticket));
 assert(!nk_dma_end(&gate,ticket+1,1));assert(!nk_dma_end(&gate,ticket,0));fail_post=1;assert(!nk_dma_end(&gate,ticket,1));assert(gate.fault&&gate.busy);assert(!nk_pool_put(&gp,h[0]));fail_post=0;assert(nk_dma_end(&gate,ticket,1));assert(nk_pool_put(&gp,h[0]));
 assert(nk_dma_begin(&gate,&ap,x,256,NK_DMA_RX,0,100,200,&ticket));assert(nk_dma_end(&gate,ticket,1));assert(nk_pool_put(&ap,x));assert(sync_count==5&&gate.completed==2);
 puts("PASS isolated pools, stale handles, DMA admission and sync failure retention");
}
static void boundaries(void){
 const uint32_t rates[]={44100,48000,88200,96000,176400,192000,352800,384000};
 for(unsigned j=0;j<8;j++){
 assert(nk_pcm_init(&ring,pcm,sizeof(pcm),rates[j],64,2048));assert(!nk_pcm_read_begin(&ring,&(uint32_t){0}));
 int32_t*w=nk_pcm_write_begin(&ring);assert(w&&!nk_pcm_write_begin(&ring));assert(!nk_pcm_write_end(&ring,2049));nk_pcm_write_cancel(&ring);
 for(unsigned i=0;i<64;i++){w=nk_pcm_write_begin(&ring);assert(w);w[0]=INT32_MIN;w[1]=INT32_MAX;assert(nk_pcm_write_end(&ring,2048));}
 assert(!nk_pcm_write_begin(&ring));assert(nk_pcm_ready_frames(&ring)==131072);assert(nk_pcm_ready_us(&ring)==(uint32_t)(UINT64_C(131072)*1000000/rates[j]));
 for(unsigned i=0;i<64;i++){uint32_t n;const int32_t*r=nk_pcm_read_begin(&ring,&n);assert(r&&n==2048&&r[0]==INT32_MIN&&r[1]==INT32_MAX);assert(!nk_pcm_read_begin(&ring,&n));assert(nk_pcm_read_end(&ring));}
 assert(!nk_pcm_read_end(&ring)&&nk_pcm_ready_frames(&ring)==0);
 }
 assert(nk_pcm_init(&ring,pcm,sizeof(pcm),384000,8,16));atomic_store(&ring.head,UINT32_MAX-2);atomic_store(&ring.tail,UINT32_MAX-2);
 for(int i=0;i<10;i++){assert(nk_pcm_write_begin(&ring));assert(nk_pcm_write_end(&ring,1));assert(nk_pcm_read_begin(&ring,&(uint32_t){0}));assert(nk_pcm_read_end(&ring));}
 puts("PASS 8 sample rates, full/empty, lease, partial blocks, counter wrap");
}
#define N 100000u
static void*producer(void*unused){(void)unused;for(uint32_t i=0;i<N;i++){
 int32_t*w;while(!(w=nk_pcm_write_begin(&ring)))sched_yield();uint32_t n=i%16+1;
 for(uint32_t k=0;k<n*2;k++)w[k]=(int32_t)(i*32+k)-1600000;
 assert(nk_pcm_write_end(&ring,n));}return 0;}
static void*consumer(void*unused){(void)unused;for(uint32_t i=0;i<N;i++){
 uint32_t n;const int32_t*r;while(!(r=nk_pcm_read_begin(&ring,&n)))sched_yield();assert(n==i%16+1);
 for(uint32_t k=0;k<n*2;k++)assert(r[k]==(int32_t)(i*32+k)-1600000);
 assert(nk_pcm_read_end(&ring));}return 0;}
int main(void){pools();boundaries();assert(nk_pcm_init(&ring,pcm,sizeof(pcm),384000,64,16));pthread_t p,c;assert(!pthread_create(&p,0,producer,0));assert(!pthread_create(&c,0,consumer,0));pthread_join(p,0);pthread_join(c,0);assert(!nk_pcm_ready_frames(&ring));puts("PASS 100000 PCM blocks / 1700000 samples exact concurrent transfer");return 0;}
