#ifndef MYY_MUSIC_LIBRARY_H
#define MYY_MUSIC_LIBRARY_H
#include "fs_ro.h"
#ifndef ML_CAPACITY
#define ML_CAPACITY 16384u
#endif
#ifndef ML_NAME_BYTES
#define ML_NAME_BYTES (2u*1024u*1024u)
#endif
#define ML_DEPTH 16u
#define ML_PATH_MAX 4095u
#define ML_BUDGET 262144u
/* Bounded PSRAM arena, Core0 owner. Names are original UTF-8, immutable.
 * Store the exact filesystem locator; no re-open by ambiguous basename. */
typedef struct {uint64_t size,valid;uint32_t first,name_off;bool contiguous;} ml_track;
typedef struct {ml_track tracks[ML_CAPACITY];char names[ML_NAME_BYTES];fs_dir dirs[ML_DEPTH];fs_entry scratch;unsigned count,depth,visited,skipped,name_used;bool done,limited;fs_result error;unsigned limit_reason;bool cached;unsigned cache_phase,cache_status,cache_count,cache_crc,cache_expected,cache_root_visits;fs_file cache_file;char prefix[ML_PATH_MAX+1u];unsigned prefix_len[ML_DEPTH];} music_library;
enum {ML_LIMIT_NONE,ML_LIMIT_TRACKS,ML_LIMIT_NAMES,ML_LIMIT_VISITS,ML_LIMIT_DEPTH};
static inline void ml_limit(music_library *m,unsigned reason,bool stop){m->limited=true;if(stop||!m->limit_reason)m->limit_reason=reason;if(stop)m->done=true;}
static inline bool ml_start(music_library *m,fs_volume *v){
    m->cached=false;m->cache_phase=0;m->count=m->visited=m->skipped=m->name_used=m->limit_reason=0;m->depth=1;m->limited=false;
    m->prefix[0]=0;m->prefix_len[0]=0;
    m->error=fs_root(v,&m->dirs[0]);m->done=m->error!=FS_OK;return !m->done;
}
static inline bool ml_add(music_library *m,const fs_entry *e){
    if(m->count>=ML_CAPACITY){ml_limit(m,ML_LIMIT_TRACKS,true);return false;}
    unsigned n=0;while(n<sizeof(e->name)&&e->name[n])n++;
    if(n==sizeof(e->name)){m->error=FS_FORMAT;m->done=true;return false;}
    unsigned pre=m->depth?m->prefix_len[m->depth-1u]:0u;
    if(pre+n>ML_PATH_MAX||m->name_used>ML_NAME_BYTES||pre+n+1u>ML_NAME_BYTES-m->name_used){ml_limit(m,ML_LIMIT_NAMES,true);return false;}
    ml_track *t=&m->tracks[m->count];*t=(ml_track){e->size,e->valid,e->first,m->name_used,e->contiguous};
    for(unsigned i=0;i<pre;i++)m->names[m->name_used+i]=m->prefix[i];
    for(unsigned i=0;i<=n;i++)m->names[m->name_used+pre+i]=e->name[i];
    m->name_used+=pre+n+1u;m->count++;return true;
}
static inline const char *ml_path(const music_library *m,unsigned index){
    if(index>=m->count||m->tracks[index].name_off>=m->name_used)return "";
    return m->names+m->tracks[index].name_off;
}
static inline const char *ml_name(const music_library *m,unsigned index){
    if(index>=m->count||m->tracks[index].name_off>=m->name_used)return "";
    const char *p=m->names+m->tracks[index].name_off,*base=p;
    for(;*p;p++)if(*p=='/')base=p+1;
    return base;
}
static inline bool ml_entry(const music_library *m,unsigned index,fs_entry *e){
    if(index>=m->count)return false;
    const ml_track *t=&m->tracks[index];if(t->name_off>=m->name_used||(m->cached&&!t->first))return false;
    *e=(fs_entry){.first=t->first,.size=t->size,.valid=t->valid,.contiguous=t->contiguous};
    const char *name=ml_name(m,index);unsigned left=m->name_used-(unsigned)(name-m->names);
    unsigned i=0;for(;i<sizeof(e->name)&&i<left;i++){e->name[i]=name[i];if(!e->name[i])return true;}
    return false;
}
static inline void ml_step(music_library *m,unsigned (*format)(const char *)){
    if(m->done)return;
    if(m->visited>=ML_BUDGET){ml_limit(m,ML_LIMIT_VISITS,true);return;}
    fs_result r=fs_next(&m->dirs[m->depth-1],&m->scratch);
    if(r==FS_END){if(!--m->depth)m->done=true;return;}
    if(r){m->error=r;m->done=true;return;}
    m->visited++;
    if(m->scratch.dir){
        if(m->depth==ML_DEPTH){m->skipped++;ml_limit(m,ML_LIMIT_DEPTH,false);return;}
        for(unsigned i=0;i<m->depth;i++)if(m->dirs[i].stream.first==m->scratch.first){m->skipped++;ml_limit(m,ML_LIMIT_DEPTH,false);return;}
        unsigned pre=m->prefix_len[m->depth-1],n=0;while(n<sizeof(m->scratch.name)&&m->scratch.name[n])n++;
        if(n==sizeof(m->scratch.name)||pre+n+1u>ML_PATH_MAX){m->skipped++;ml_limit(m,ML_LIMIT_NAMES,false);return;}
        for(unsigned i=0;i<n;i++){m->prefix[pre+i]=m->scratch.name[i];}m->prefix[pre+n]='/';m->prefix[pre+n+1]=0;m->prefix_len[m->depth]=pre+n+1u;
        r=fs_dir_open(m->dirs[m->depth-1].stream.v,&m->scratch,&m->dirs[m->depth]);
        if(r){m->error=r;m->done=true;return;}m->depth++;
    }else if(format(m->scratch.name)&&m->scratch.size)(void)ml_add(m,&m->scratch);
}
static inline unsigned ml_move(unsigned index,unsigned count,int delta){
    if(!count||index>=count)return 0;
    return delta<0?(index?index-1:count-1):delta>0?(index+1==count?0:index+1):index;
}
/* Current bitmap renderer has no Unicode glyph atlas. Preserve original names
 * in the index and serial log; emit one visible '?' per Unicode codepoint. */
static inline void ml_preview(const char *name,char *out,unsigned cap){
    if(!cap)return;
    unsigned n=0;while(*name&&n+1u<cap){unsigned char c=(unsigned char)*name++;
        if((c&0xc0u)==0x80u)continue;
        out[n++]=c>=32u&&c<127u?(char)c:'?';
    }out[n]=0;while(++n<cap)out[n]=0;
}
#endif
