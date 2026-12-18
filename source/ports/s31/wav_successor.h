#ifndef MYY_WAV_SUCCESSOR_H
#define MYY_WAV_SUCCESSOR_H
#include "wav_source.h"
#include "track_span.h"
/* Core0 only. Cache-only preparation; no live decoder state or cursor changes.
 * A validated head is a private snapshot, not a pointer into the SD cache. */
typedef struct {
    st_service *service;
    fs_entry entry;
    wav_info info;
    unsigned index, reads;
    uint32_t handle;
    bool ready,mp3,flac;
    uint8_t raw[MYY_I2S_FRAMES*8u];
    uint32_t words[MYY_STREAM_WORDS];
} myy_wav_successor;
static inline bool myy_wav_same_spec(wav_info a,wav_info b){
    return a.rate==b.rate&&a.bits==b.bits&&a.channels==b.channels&&a.align==b.align;
}
static inline bool myy_wav_successor_read(void *ctx,uint64_t off,uint8_t *out,unsigned n){
    myy_wav_successor *p=ctx;
    return ++p->reads<=24u&&st_read_cached_at(p->service,p->handle,off,out,n);
}
static inline bool myy_wav_successor_matches(const myy_wav_successor *p,st_service *st,const fs_entry *e,unsigned index){
    return p->ready&&st&&st->online&&!st->fault&&e&&p->service==st&&p->index==index&&
           p->entry.first==e->first&&p->entry.size==e->size&&p->entry.valid==e->valid&&p->entry.contiguous==e->contiguous;
}
static inline bool myy_wav_successor_prepare(myy_wav_successor *p,st_service *st,const fs_entry *e,unsigned index,wav_info current){
    p->ready=false;p->mp3=false;p->flac=false;
    if(!st||!st->online||st->fault||!e||e->dir||e->valid!=e->size||myy_source_format(e->name)!=1u||
       (current.rate!=32000u&&current.rate!=44100u&&current.rate!=48000u))return false;
    p->service=st;p->reads=0;
    if(st_open(st,e,&p->handle))return false;
    bool ok=!wav_parse(myy_wav_successor_read,p,e->size,&p->info)&&
        myy_wav_same_spec(current,p->info)&&p->info.frames>=MYY_I2S_FRAMES&&
        myy_wav_successor_read(p,p->info.offset,p->raw,MYY_I2S_FRAMES*p->info.align)&&
        wav_unpack(&p->info,p->raw,MYY_I2S_FRAMES,p->words);
    if(st_close(st,p->handle))ok=false;
    if(ok){p->entry=*e;p->index=index;p->ready=true;}
    return ok;
}
/* fs_open/fs_seek are metadata-only; no backend read. Transfer ownership
 * only after successful setup. Caller still owns old source until success. */
static inline bool myy_wav_successor_take(myy_wav_successor *p,myy_wav_source *next,unsigned frames){
    if(!p->ready||!p->service||!p->service->online||p->service->fault||!frames||frames>MYY_I2S_FRAMES)return false;
    uint32_t h;
    if(st_open(p->service,&p->entry,&h))return false;
    if(st_seek(p->service,h,p->info.offset+(uint64_t)frames*p->info.align)){
        (void)st_close(p->service,h);return false;
    }
    *next=(myy_wav_source){.service=p->service,.handle=h,.info=p->info,.frames=frames,.live=true};
    p->ready=false;return true;
}
#endif
