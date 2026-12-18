#include <assert.h>
#include <stdio.h>
#include "resident.h"
#include "storage_overlap.h"
/* A fake timed DMA wait runs through the same priority dispatcher and
 * overlap observer. No hardware timing or audio payload claim. */
static nr_sched s;static st_overlap o;static uint32_t ticks,progress;
static unsigned audio_calls,storage_calls;
static uint32_t now(void){return ticks;}
static bool audio(void *p){(void)p;assert(s.active==0);audio_calls++;ticks+=12000;progress++;return true;}
static bool storage(void *p){(void)p;assert(s.active==1);storage_calls++;assert(so_begin(&o,progress,ticks));
    for(unsigned j=0;j<100;j++){
        ticks+=3200;
        if(so_due(&o,ticks)){uint32_t start=ticks;assert(nr_post(&s,0)&&nr_run(&s)==1);assert(s.active==1);assert(so_checkpoint(&o,progress,start,true));}
    }
    assert(so_end(&o,progress,ticks));return true;
}
int main(void){
    ticks=UINT32_MAX-16000;progress=SO_START;nr_init(&s,now);assert(nr_add(&s,0,audio,0)==0&&nr_add(&s,2,storage,0)==1);
    for(unsigned j=0;j<20;j++)assert(nr_post(&s,1)&&nr_run(&s)==1);
    assert(so_pass(&o)&&o.steps==20&&o.checkpoints==audio_calls&&o.last-o.first==audio_calls&&s.checkpoints==audio_calls);
    assert(s.root_wall_cycles==s.task[0].own_wall_cycles+s.task[1].own_wall_cycles&&storage_calls==20);
    st_overlap f={0};assert(!so_begin(&f,SO_START-1,0)&&!so_begin(&f,SO_LIMIT,0));
    assert(so_begin(&f,SO_START,0)&&!so_begin(&f,SO_START,1));assert(!so_checkpoint(&f,SO_START,SO_MAX_GAP+1,true));
    /* Do not suppress audio callbacks just because qualification has failed. */
    assert(so_due(&f,SO_MAX_GAP+1+SO_INTERVAL));assert(!so_end(&f,SO_START+1,SO_MAX_GAP+1+SO_INTERVAL)&&!so_pass(&f));
    f=(st_overlap){0};assert(so_begin(&f,SO_START,0));assert(!so_checkpoint(&f,0,SO_INTERVAL,false));assert(!so_end(&f,0,SO_INTERVAL)&&!so_pass(&f));
    f=(st_overlap){0};assert(so_begin(&f,SO_START,0)&&so_checkpoint(&f,SO_START,SO_INTERVAL,true)&&so_end(&f,SO_START,SO_INTERVAL));assert(!so_pass(&f));
    assert(so_begin(&f,SO_START+1,2*SO_INTERVAL)&&so_end(&f,SO_START+2,2*SO_INTERVAL));assert(so_pass(&f));
    assert(!so_begin(&f,SO_START,3*SO_INTERVAL));
    f=(st_overlap){0};assert(so_begin(&f,SO_LIMIT-1,0));assert(!so_end(&f,SO_LIMIT,1)&&!so_pass(&f));
    puts("PASS storage overlap nested audio, wrap-safe checkpoint gaps, no double accounting, no progress/window/latency rejection");
}
