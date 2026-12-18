#ifndef MYY_PLAYER_PERSISTENCE_H
#define MYY_PLAYER_PERSISTENCE_H
#include "music_library_cache.h"
#include "player_journal.h"
/* Device-owned persisted catalog contains paths and lengths, never clusters. */
#define MP_LIB_VERSION 1u
#define MP_STATE_VERSION 2u
#define MP_STATE_BYTES 64u
#define MP_NONE 0xffffffffu
typedef struct {uint32_t a,b,size_lo,size_hi;} mp_identity;
typedef struct {mp_identity selected,browse;unsigned volume,mode,pos,seconds,duration,filter,gain,eq,balance;} mp_state;
static inline mp_identity mp_track_id(const music_library *m,unsigned i){
    if(i>=m->count)return (mp_identity){0};
    const unsigned char *s=(const unsigned char*)ml_path(m,i);unsigned n=0;uint32_t h=2166136261u;
    while(s[n]){h=(h^s[n])*16777619u;n++;}
    return (mp_identity){sd_crc32(s,n),h,(uint32_t)m->tracks[i].size,(uint32_t)(m->tracks[i].size>>32)};
}
static inline bool mp_eq(mp_identity a,mp_identity b){return a.a==b.a&&a.b==b.b&&a.size_lo==b.size_lo&&a.size_hi==b.size_hi;}
static inline unsigned mp_find(const music_library *m,mp_identity id){
    unsigned match=MP_NONE;
    if(!id.size_lo&&!id.size_hi)return match;
    for(unsigned i=0;i<m->count;i++)if(mp_eq(id,mp_track_id(m,i))){if(match!=MP_NONE)return MP_NONE;match=i;}
    return match;
}
static inline bool mp_catalog_restore(music_library *m,const pj_io *io,uint32_t id0,uint32_t id1,unsigned (*format)(const char *)){
    pj_record r=pj_latest(io,PJ_LIBRARY,id0,id1,true);uint8_t h[12],records[240];
    if(!pj_payload(io,&r,0,h,sizeof h)||pj_get(h)!=MP_LIB_VERSION)return false;
    unsigned count=pj_get(h+4),used=pj_get(h+8);
    if(count>ML_CAPACITY||used>ML_NAME_BYTES||used>r.length||12u+count*12u+((used+3u)&~3u)!=r.length||(!count!=!used))return false;
    m->done=m->cached=false;m->count=m->name_used=0;
    for(unsigned i=0;i<used;){unsigned n=used-i>256u?256u:used-i;if(!pj_payload(io,&r,12u+count*12u+i,m->names+i,n))goto bad;i+=n;}
    unsigned off=0;
    for(unsigned i=0;i<count;i++){
        if(i%20u==0){unsigned k=count-i;if(k>20u)k=20u;if(!pj_payload(io,&r,12u+i*12u,records,k*12u))goto bad;}
        const uint8_t *t=records+(i%20u)*12u;
        if(pj_get(t+8)!=off||off>=used)goto bad;
        uint64_t size=(uint64_t)pj_get(t)|((uint64_t)pj_get(t+4)<<32);unsigned n=0;
        while(off+n<used&&m->names[off+n]&&n<=ML_PATH_MAX)n++;
        if(!size||!n||n>ML_PATH_MAX||off+n>=used||!mlc_path_valid(m->names+off,n)||!format(m->names+off))goto bad;
        m->tracks[i]=(ml_track){.size=size,.name_off=off};off+=n+1u;
    }
    if(off!=used)goto bad;
    m->count=count;m->name_used=used;m->depth=m->visited=m->skipped=m->limit_reason=0;m->limited=false;m->error=FS_OK;m->cached=m->done=true;m->cache_phase=ML_CACHE_NONE;m->cache_status=ML_CACHE_LOADED;return true;
 bad:m->count=m->name_used=0;return false;
}
static inline bool mp_catalog_save(const music_library *m,const pj_io *io,uint32_t id0,uint32_t id1){
    if(!m->done||m->error||m->limited||m->count>ML_CAPACITY||m->name_used>ML_NAME_BYTES)return false;
    unsigned used=m->name_used,len=12u+m->count*12u+((used+3u)&~3u);pj_writer w;
    if(!pj_begin(&w,io,PJ_LIBRARY,id0,id1,len))return false;
    uint8_t b[12];pj_put(b,MP_LIB_VERSION);pj_put(b+4,m->count);pj_put(b+8,used);if(!pj_append(&w,b,sizeof b))return false;
    uint8_t records[240];
    for(unsigned i=0;i<m->count;){unsigned k=m->count-i;if(k>20u)k=20u;for(unsigned j=0;j<k;j++){const ml_track *t=&m->tracks[i+j];uint8_t *q=records+j*12u;pj_put(q,(uint32_t)t->size);pj_put(q+4,(uint32_t)(t->size>>32));pj_put(q+8,t->name_off);}if(!pj_append(&w,records,k*12u))return false;i+=k;}
    for(unsigned i=0;i<(used&~3u);){unsigned n=(used&~3u)-i;if(n>256u)n=256u;if(!pj_append(&w,m->names+i,n))return false;i+=n;}
    if(used&3u){uint8_t tail[4]={0};for(unsigned i=0;i<(used&3u);i++)tail[i]=(uint8_t)m->names[(used&~3u)+i];if(!pj_append(&w,tail,4))return false;}
    return pj_finish(&w);
}
static inline void mp_id_put(uint8_t *b,mp_identity id){pj_put(b,id.a);pj_put(b+4,id.b);pj_put(b+8,id.size_lo);pj_put(b+12,id.size_hi);}
static inline mp_identity mp_id_get(const uint8_t *b){return (mp_identity){pj_get(b),pj_get(b+4),pj_get(b+8),pj_get(b+12)};}
static inline void mp_state_encode(const mp_state *s,uint8_t b[MP_STATE_BYTES]){
    for(unsigned i=0;i<MP_STATE_BYTES;i++)b[i]=0;
    pj_put(b,MP_STATE_VERSION);pj_put(b+4,s->volume);pj_put(b+8,s->mode);pj_put(b+12,s->pos);mp_id_put(b+16,s->selected);mp_id_put(b+32,s->browse);pj_put(b+48,s->seconds);pj_put(b+52,s->duration);
    b[56]=(uint8_t)(s->filter<5u?s->filter:0u);
    b[57]=(uint8_t)(s->gain<4u?s->gain:0u);
    b[58]=(uint8_t)(s->eq<6u?s->eq:0u);
    b[59]=(uint8_t)(s->balance<13u?s->balance:0u);
}
static inline bool mp_state_restore(const pj_io *io,uint32_t a,uint32_t b,mp_state *s){
    pj_record r=pj_latest(io,PJ_STATE,a,b,true);uint8_t h[MP_STATE_BYTES];
    if(r.length!=sizeof h||!pj_payload(io,&r,0,h,sizeof h)||pj_get(h)!=MP_STATE_VERSION||pj_get(h+4)>60u||pj_get(h+8)>3u||pj_get(h+12)>999u||pj_get(h+48)>pj_get(h+52)||h[56]>=5u||h[57]>=4u||h[58]>=6u||h[59]>=13u)return false;
    *s=(mp_state){mp_id_get(h+16),mp_id_get(h+32),pj_get(h+4),pj_get(h+8),pj_get(h+12),pj_get(h+48),pj_get(h+52),h[56],h[57],h[58],h[59]};return true;
}
static inline bool mp_state_save(const pj_io *io,uint32_t a,uint32_t b,const mp_state *s){
    if(s->volume>60u||s->mode>3u||s->pos>999u||s->seconds>s->duration||s->filter>=5u||s->gain>=4u||s->eq>=6u||s->balance>=13u)return false;
    uint8_t h[MP_STATE_BYTES],old[MP_STATE_BYTES];mp_state_encode(s,h);
    pj_record r=pj_latest(io,PJ_STATE,a,b,true);
    if(r.length==sizeof old&&pj_payload(io,&r,0,old,sizeof old)){unsigned i=0;while(i<sizeof h&&old[i]==h[i])i++;if(i==sizeof h)return true;}
    pj_writer w;return pj_begin(&w,io,PJ_STATE,a,b,sizeof h)&&pj_append(&w,h,sizeof h)&&pj_finish(&w);
}
/* Small incremental verification cursor. Check current directory order/paths
 * and size; changed catalog rebuilt only when idle. No second full index. */
typedef struct {fs_dir dirs[ML_DEPTH];fs_entry entry;char path[ML_PATH_MAX+1u];unsigned lens[ML_DEPTH],depth,visited,index;bool done,changed,error;} mp_verify;
static inline void mp_verify_start(mp_verify *v,fs_volume *vol){v->depth=1;v->visited=v->index=0;v->done=v->changed=v->error=false;v->lens[0]=0;v->path[0]=0;if(fs_root(vol,&v->dirs[0]))v->done=v->error=true;}
static inline void mp_verify_step(mp_verify *v,music_library *m,unsigned (*format)(const char *)){
    if(v->done)return;
    if(v->visited>=ML_BUDGET){v->done=v->error=true;return;}
    fs_result r=fs_next(&v->dirs[v->depth-1u],&v->entry);
    if(r==FS_END){if(!--v->depth){v->done=true;v->changed=v->index!=m->count;}return;}
    if(r){v->done=v->error=true;return;}
    v->visited++;unsigned n=0,pre=v->lens[v->depth-1u];while(n<sizeof v->entry.name&&v->entry.name[n])n++;
    if(n==sizeof v->entry.name||pre+n>ML_PATH_MAX){v->done=v->error=true;return;}
    if(v->entry.dir){
        if(v->depth==ML_DEPTH||pre+n+1u>ML_PATH_MAX){v->done=v->error=true;return;}
        for(unsigned j=0;j<v->depth;j++)if(v->dirs[j].stream.first==v->entry.first){v->done=v->error=true;return;}
        for(unsigned j=0;j<n;j++){v->path[pre+j]=v->entry.name[j];}v->path[pre+n]='/';v->lens[v->depth]=pre+n+1u;
        if(fs_dir_open(v->dirs[v->depth-1u].stream.v,&v->entry,&v->dirs[v->depth])){v->done=v->error=true;return;}v->depth++;return;
    }
    if(!v->entry.size||!format(v->entry.name))return;
    for(unsigned j=0;j<n;j++){v->path[pre+j]=v->entry.name[j];}v->path[pre+n]=0;
    const char *p=ml_path(m,v->index);unsigned i=0;while(i<pre+n&&p[i]&&p[i]==v->path[i])i++;
    if(v->index>=m->count||i!=pre+n||p[i]||m->tracks[v->index].size!=v->entry.size){v->done=v->changed=true;return;}
    /* Already walked the actual directory entry: retain the validated locator
     * in RAM only. Do not alter on-flash format or trust persisted clusters. */
    fs_file f;
    if(fs_open(v->dirs[v->depth-1u].stream.v,&v->entry,&f)){v->done=v->error=true;return;}
    ml_track *t=&m->tracks[v->index];t->first=v->entry.first;t->valid=v->entry.valid;t->contiguous=v->entry.contiguous;
    v->index++;
}
#endif
