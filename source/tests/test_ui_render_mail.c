#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include "ui_render_mail.h"
#define N 100000u
static myy_render_mail mail;
static myy_wm_scene scene_for(unsigned k){
    return (myy_wm_scene){{{(int)(k%300u),(int)(k%390u),192+k%65u,k%256u},{(int)(k%100u),(int)(k%200u),256,255}},k%2u};
}
static void *worker(void *unused){
    (void)unused;
    for(unsigned i=1;i<=N;i++){
        myy_wm_scene s;uint32_t ms;
        while(!myy_render_take(&mail,&s,&ms))sched_yield();
        assert(ms==i);assert(myy_wm_dirty(s,scene_for(i))==0);
        assert(s.view[0].x==scene_for(i).view[0].x&&s.view[0].y==scene_for(i).view[0].y&&s.top==i%2u);
        myy_render_finish(&mail,(myy_render_stats){.frames=i,.job_max=i*3u},true);
    }
    return NULL;
}
int main(void){
    pthread_t th;assert(!pthread_create(&th,NULL,worker,NULL));
    for(unsigned i=1;i<=N;i++){
        assert(myy_render_submit(&mail,scene_for(i),i));
        /* A ready/busy/done mailbox cannot be overwritten. */
        assert(!myy_render_submit(&mail,scene_for(i+1),i+1));
        myy_render_stats result;while(!myy_render_collect(&mail,&result))sched_yield();
        assert(result.frames==i&&result.job_max==i*3u);
    }
    assert(!pthread_join(th,NULL));
    myy_wm_scene s;uint32_t ms;myy_render_stats result;
    assert(!myy_render_take(&mail,&s,&ms));
    assert(myy_render_submit(&mail,scene_for(1),1));assert(myy_render_take(&mail,&s,&ms));
    myy_render_finish(&mail,(myy_render_stats){0},false);
    assert(!myy_render_collect(&mail,&result));assert(!myy_render_submit(&mail,s,ms));
    assert(atomic_load(&mail.state)==MYY_RENDER_FAIL);
    puts("PASS render mailbox 100000 concurrent immutable scene/result transfers; failure cannot recycle");
}
