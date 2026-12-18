#include <assert.h>
#include <stdio.h>
#include <pthread.h>
#include <sched.h>
#include "pcm_verify_async.h"
#include "pcm_crc_fast.h"
static myy_pcm_verify_queue q;
static uint32_t buffers[MYY_PCM_POOL][MYY_STREAM_WORDS],tags[MYY_PCM_POOL],crc[MYY_PCM_POOL],table[8][256];
static atomic_bool terminate;
static atomic_uint worker_count;
static bool check(uint32_t b){unsigned slot=MYY_PCM_INDEX(b);return tags[slot]==b&&myy_crc_fast_block(table,buffers[slot])==crc[slot];}
static bool worker_check(uint32_t b){bool ok=check(b);atomic_fetch_add_explicit(&worker_count,1,memory_order_relaxed);return ok;}
static void *worker(void *arg){(void)arg;while(!atomic_load_explicit(&terminate,memory_order_acquire)){if(!myy_verify_pending(&q)||!myy_verify_step(&q,worker_check))sched_yield();}return 0;}
static void fill(uint32_t b,bool bad){
 unsigned k=MYY_PCM_INDEX(b);
 for(unsigned j=0;j<MYY_STREAM_WORDS;j++)buffers[k][j]=b*2654435761u+j*17u;
 tags[k]=b;crc[k]=myy_crc_fast_block(table,buffers[k]);if(bad)buffers[k][100]^=8;
}
int main(void){
 myy_crc_fast_init(table);
 uint32_t base=UINT32_MAX-31u;
 assert(myy_verify_reset(&q,base));myy_verify_enable(&q);
 for(unsigned i=0;i<MYY_PCM_POOL;i++)fill(base+i,i==7);
 assert(myy_verify_publish(&q,base+16));
 assert(!myy_verify_publish(&q,base+32)); /* head advanced; wake already pending */
 assert(!myy_verify_publish(&q,base+65)); /* over capacity */
 assert(myy_verify_result(&q,base)==MYY_VERIFY_WAIT);
 assert(myy_verify_claim(&q));assert(!myy_verify_step(&q,check));myy_verify_disable(&q);assert(!myy_verify_reset(&q,0));myy_verify_release(&q);
 assert(myy_verify_reset(&q,base));myy_verify_enable(&q);
 pthread_t th;assert(!pthread_create(&th,0,worker,0));
 unsigned helped=0,cached=0,bad=0;
 for(unsigned i=0;i<60000;i++){
    uint32_t b=base+i;
    unsigned upto=i+16u; /* simulated EOF releases exactly the prefix, never a live descriptor */
    (void)myy_verify_publish(&q,base+upto);
    unsigned r;
    while((r=myy_verify_result(&q,b))==MYY_VERIFY_WAIT){
       if(myy_verify_step(&q,check))helped++;
       else sched_yield();
    }
    if(r==MYY_VERIFY_BAD){assert(i==7||i%997==100);bad++;}
    else {assert(i!=7&&i%997!=100);cached++;}
    /* Old result acquired; only now may a new block overwrite its slot. */
    unsigned next=i+MYY_PCM_POOL;fill(b+MYY_PCM_POOL,next%997==100);
 }
 myy_verify_disable(&q);atomic_store_explicit(&terminate,true,memory_order_release);assert(!pthread_join(th,0));
 assert(bad>0&&cached+bad==60000&&atomic_load(&worker_count)>0);
 assert(myy_verify_reset(&q,0));myy_verify_enable(&q);fill(0,false);assert(myy_verify_publish(&q,1));assert(myy_verify_step(&q,check));assert(myy_verify_result(&q,0)==MYY_VERIFY_GOOD);
 printf("PASS 60000 retired DMA blocks, wrap, %u injected corruptions, Core1=%u Core0=%u, safe recycle and restart\n",bad,atomic_load(&worker_count),helped);
}
