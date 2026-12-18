#ifndef MYY_MUSIC_LIBRARY_CACHE_H
#define MYY_MUSIC_LIBRARY_CACHE_H
#include "music_library.h"
#include "sd_native.h"
/* Optional PC-generated, read-only manifest. No disk cluster address is trusted
 * from the manifest: resolve a real directory entry before first playback.
 * On-card bytes: 8 magic, LE count, LE payload CRC32; records: LE u16 path
 * length, LE u64 file length, path UTF-8 without terminator. */
#define ML_CACHE_PATH_MAX 4095u
#define ML_CACHE_ROOT_MAX 4096u
enum {ML_CACHE_NONE,ML_CACHE_PROBE,ML_CACHE_READ};
enum {ML_CACHE_ABSENT,ML_CACHE_INVALID,ML_CACHE_LOADED,ML_CACHE_STALE};
static inline uint32_t mlc_le32(const uint8_t *p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static inline bool mlc_equal(const char *a,const char *b,unsigned n){
    for(unsigned i=0;i<n;i++){
        unsigned x=(uint8_t)a[i],y=(uint8_t)b[i];
        if(!x||!y)return false;
        if(x>='a'&&x<='z')x-=32;
        if(y>='a'&&y<='z')y-=32;
        if(x!=y)return false;
    }return a[n]==0;
}
static inline bool mlc_read(fs_file *f,uint8_t *p,unsigned n){unsigned got=0;return fs_read(f,p,n,&got)==FS_OK&&got==n;}
static inline void mlc_fallback(music_library *m,fs_volume *v,unsigned status){(void)ml_start(m,v);m->cache_status=status;}
static inline void mlc_start(music_library *m,fs_volume *v){
    m->cache_status=ML_CACHE_ABSENT;
    if(ml_start(m,v)){m->cache_phase=ML_CACHE_PROBE;m->cache_root_visits=0;}
}
static inline bool mlc_path_valid(const char *p,unsigned n){
    unsigned len=0,parts=1;
    for(unsigned i=0;i<=n;i++){
        unsigned c=(uint8_t)p[i];
        if(i==n||c=='/'){
            if(!len||len>=sizeof(((fs_entry*)0)->name)|| (len==1&&p[i-1]=='.') || (len==2&&p[i-1]=='.'&&p[i-2]=='.'))return false;
            if(i!=n&&++parts>ML_DEPTH)return false;
            len=0;
        }else{if(c<32||c==127||c=='\\'||c==':')return false;len++;}
    }return true;
}
/* Incremental: one root entry or at most 16 records per poll. */
static inline void mlc_step(music_library *m,fs_volume *v,unsigned (*format)(const char *)){
    if(m->done)return;
    if(m->cache_phase==ML_CACHE_PROBE){
        fs_result r=fs_next(&m->dirs[0],&m->scratch);
        if(r||++m->cache_root_visits>ML_CACHE_ROOT_MAX){mlc_fallback(m,v,r==FS_END||!r?ML_CACHE_ABSENT:ML_CACHE_INVALID);return;}
        if(m->scratch.dir||!mlc_equal(m->scratch.name,"MYYLIB.IDX",10))return;
        uint8_t h[16];
        if(m->scratch.size<16||m->scratch.size!=m->scratch.valid||m->scratch.size>16u+ML_NAME_BYTES+10u*ML_CAPACITY||fs_open(v,&m->scratch,&m->cache_file)||!mlc_read(&m->cache_file,h,sizeof h)||mlc_le32(h)!=0x4c59594du||mlc_le32(h+4)!=0x31584449u){mlc_fallback(m,v,ML_CACHE_INVALID);return;}
        m->cache_count=mlc_le32(h+8);m->cache_expected=mlc_le32(h+12);m->cache_crc=~0u;
        if(!m->cache_count||m->cache_count>ML_CAPACITY){mlc_fallback(m,v,ML_CACHE_INVALID);return;}
        m->cache_phase=ML_CACHE_READ;return;
    }
    if(m->cache_phase==ML_CACHE_READ){
        for(unsigned i=0;i<16&&m->count<m->cache_count;i++){
            uint8_t h[10];if(!mlc_read(&m->cache_file,h,sizeof h))goto invalid;
            unsigned n=(unsigned)h[0]|(unsigned)h[1]<<8;
            uint64_t size=(uint64_t)mlc_le32(h+2)|((uint64_t)mlc_le32(h+6)<<32);
            if(!n||n>ML_CACHE_PATH_MAX||!size||n+1u>ML_NAME_BYTES-m->name_used)goto invalid;
            char *p=m->names+m->name_used;
            if(!mlc_read(&m->cache_file,(uint8_t*)p,n))goto invalid;
            p[n]=0;if(!mlc_path_valid(p,n)||!format(p))goto invalid;
            m->cache_crc=sd_crc32_update(m->cache_crc,h,sizeof h);m->cache_crc=sd_crc32_update(m->cache_crc,(const uint8_t*)p,n);
            m->tracks[m->count++]=(ml_track){.size=size,.name_off=m->name_used};m->name_used+=n+1u;
        }
        if(m->count==m->cache_count){
            if(m->cache_file.pos!=m->cache_file.size||~m->cache_crc!=m->cache_expected)goto invalid;
            m->cache_phase=ML_CACHE_NONE;m->cache_status=ML_CACHE_LOADED;m->cached=m->done=true;m->depth=0;
        }return;
    invalid: mlc_fallback(m,v,ML_CACHE_INVALID);return;
    }
    ml_step(m,format);
}
/* Resolve a path against current media, not old FAT/exFAT cluster addresses.
 * Keep the resolved locator only within the current mount/session. */
static inline bool mlc_entry(music_library *m,fs_volume *v,unsigned index,fs_entry *e,void (*feed)(void)){
    if(!m->cached||index>=m->count||m->tracks[index].first)return ml_entry(m,index,e);
    ml_track *t=&m->tracks[index];const char *p=m->names+t->name_off;unsigned budget=ML_BUDGET;
    fs_dir *d=&m->dirs[0];if(fs_root(v,d))return false;
    for(unsigned depth=0;depth<ML_DEPTH;depth++){
        unsigned len=0;while(p[len]&&p[len]!='/')len++;
        bool dir=p[len]=='/';bool found=false;
        while(budget){budget--;fs_result r=fs_next(d,e);if(feed)feed();if(r)return false;
            if(e->dir==dir&&mlc_equal(e->name,p,len)){found=true;break;}}
        if(!found)return false;
        if(!dir){if(e->size!=t->size||!e->first||e->valid>e->size)return false;
            t->first=e->first;t->valid=e->valid;t->contiguous=e->contiguous;return true;}
        if(fs_dir_open(v,e,d))return false;
        p+=len+1u;
    }return false;
}
#endif
