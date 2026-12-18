#include "storage_ro.h"
/* Ordered by recency, not a wrapping timestamp. Prefer invalid lines. */
static void touch(st_service *s,unsigned line){
    unsigned i=0;
    while(i<ST_LINES&&s->recent[i]!=line)i++;
    if(i==ST_LINES)return;
    while(i){s->recent[i]=s->recent[i-1u];i--;}
    s->recent[0]=(uint8_t)line;
}
static const uint8_t *line_ptr(const st_line *l,const uint8_t *data,uint64_t lba,unsigned *avail){
    if(!l->valid||lba<l->base||lba-l->base>=l->count)return 0;
    unsigned i=(unsigned)(lba-l->base);*avail=(l->count-i)*512u;return data+i*512u;
}
static const uint8_t *prime_ptr(st_service *s,uint64_t lba,unsigned *avail){
    if(!s->prime_cache)return 0;
    for(unsigned i=0;i<ST_PRIME_LINES;i++){
        const uint8_t *p=line_ptr(&s->prime[i],s->prime_cache+i*ST_LINE_BYTES,lba,avail);if(p)return p;
    }
    return 0;
}
static const uint8_t *ahead_ptr(st_service *s,uint64_t lba,unsigned *avail){
    if(!s->ahead_cache)return 0;
    for(unsigned i=0;i<ST_AHEAD_LINES;i++){
        const uint8_t *p=line_ptr(&s->ahead[i],s->ahead_cache+i*ST_LINE_BYTES,lba,avail);
        if(p)return p;
    }
    return 0;
}
static const uint8_t *resident_ptr(st_service *s,uint64_t lba,unsigned *avail){
    for(unsigned i=0;i<ST_LINES;i++){
        const uint8_t *p=line_ptr(&s->line[i],s->cache+i*ST_LINE_BYTES,lba,avail);if(p)return p;
    }
    const uint8_t *p=prime_ptr(s,lba,avail);return p?p:ahead_ptr(s,lba,avail);
}
static void copy_bytes(uint8_t *d,const uint8_t *p,unsigned n){__builtin_memmove(d,p,n);}
static bool fetch(void *p,uint64_t lba,uint8_t out[512]){
    st_service *s=p;if(!s->online||s->fault||lba>=s->sectors)return false;
    unsigned i;for(i=0;i<ST_LINES;i++)if(s->line[i].valid&&lba>=s->line[i].base&&lba-s->line[i].base<s->line[i].count)break;
    if(i==ST_LINES){
        unsigned avail;const uint8_t *pref=prime_ptr(s,lba,&avail);
        if(pref){s->hits++;s->prime_hits++;copy_bytes(out,pref,512u);return true;}
        pref=ahead_ptr(s,lba,&avail);
        if(pref){s->hits++;s->ahead_hits++;copy_bytes(out,pref,512u);return true;}
        i=s->recent[ST_LINES-1u];
        for(unsigned j=0;j<ST_LINES;j++){if(!s->line[j].valid){i=j;break;}}
        st_line *l=&s->line[i];l->valid=false;
        uint64_t base=lba-lba%s->blocks;unsigned n=s->sectors-base<s->blocks?(unsigned)(s->sectors-base):s->blocks;
        s->misses++;s->commands++;
        if(!s->read(s->ctx,base,n,s->cache+i*ST_LINE_BYTES)){s->fault=true;st_offline(s);return false;}
        *l=(st_line){base,n,true};s->cache_generation++;
    }else s->hits++;
    touch(s,i);
    uint8_t *src=s->cache+i*ST_LINE_BYTES+(unsigned)(lba-s->line[i].base)*512;
    copy_bytes(out,src,512u);
    return true;
}
static uint64_t mount_serial;
void st_offline(st_service *s){s->mount_token=0;s->candidate=(fs_file){0};s->missing=false;s->fat_valid=false;s->online=false;s->volume.cache_ok=false;for(unsigned i=0;i<ST_LINES;i++)s->line[i].valid=false;for(unsigned i=0;i<ST_HANDLES;i++)s->slot[i].live=false;for(unsigned i=0;i<ST_PRIME_LINES;i++)s->prime[i].valid=false;s->prime_cache=0;st_ahead_attach(s,0);}
fs_result st_mount(st_service *s,void *ctx,uint64_t sectors,st_read_blocks read,uint8_t *cache,unsigned blocks){
    if(!s||!read||!cache||!sectors||!blocks||blocks>32)return FS_RANGE;
    st_offline(s);s->ctx=ctx;s->read=read;s->cache=cache;s->sectors=sectors;s->blocks=blocks;s->commands=s->hits=s->misses=s->seek_reuses=0;s->prime_reads=s->prime_hits=s->window_hits=s->window_fills=s->window_demands=0;for(unsigned i=0;i<ST_LINES;i++)s->recent[i]=(uint8_t)i;s->ahead_hits=0;s->fault=false;s->online=true;
    fs_result r=fs_mount(&s->volume,(fs_device){s,sectors,fetch});if(r)st_offline(s);else s->mount_token=++mount_serial;return r;
}
static st_slot *lookup(st_service *s,uint32_t h){unsigned i=h&3;return s&&s->online&&s->slot[i].live&&s->slot[i].gen==(h>>2)?&s->slot[i]:0;}
fs_result st_open(st_service *s,const fs_entry *e,uint32_t *h){if(!s||!s->online||!e||!h)return FS_RANGE;for(unsigned i=0;i<ST_HANDLES;i++)if(!s->slot[i].live&&s->slot[i].gen<0x3fffffffu){st_slot *p=&s->slot[i];fs_result r=fs_open(&s->volume,e,&p->file);if(r)return r;p->gen++;p->seek_used=0;p->live=true;*h=(p->gen<<2)|i;return FS_OK;}return FS_RANGE;}
static void remember(st_slot *p){
    fs_file *f=&p->file;
    if(f->contiguous||f->index<ST_SEEK_STRIDE)return;
    /* One point per stride-sized region; no linear scan on normal reads. */
    unsigned region=(unsigned)(f->index/ST_SEEK_STRIDE);
    unsigned i=region%ST_SEEK_POINTS;
    if((p->seek_used&(1u<<i))&&p->seek[i].index/ST_SEEK_STRIDE==region)return;
    p->seek[i]=(st_seek_point){f->index,f->cluster,f->anchor,f->power,f->span};
    p->seek_used|=1u<<i;
}
fs_result st_read(st_service *s,uint32_t h,uint8_t *out,unsigned n,unsigned *got){
    if(!got)return FS_RANGE;
    *got=0;
    st_slot *p=lookup(s,h);
    if(!p)return FS_RANGE;
    fs_result r=fs_read(&p->file,out,n,got);
    if(r==FS_OK&&*got)remember(p);
    return r;
}
fs_result st_seek(st_service *s,uint32_t h,uint64_t off){
    st_slot *p=lookup(s,h);
    if(!p)return FS_RANGE;
    fs_file *f=&p->file;
    fs_result r=fs_seek(f,off);
    if(r||f->contiguous||!p->seek_used)return r;
    uint64_t cb=(uint64_t)s->volume.spc*512u;
    if(!cb)return r;
    uint64_t target=off/cb;
    if(target>=f->index&&target-f->index<ST_SEEK_STRIDE)return r;
    uint64_t best=f->index<=target?f->index:0;
    const st_seek_point *point=0;
    for(unsigned i=0;i<ST_SEEK_POINTS;i++){
        if((p->seek_used&(1u<<i))&&p->seek[i].index<=target&&p->seek[i].index>best){
            point=&p->seek[i];best=point->index;
        }
    }
    if(point){
        f->index=point->index;f->cluster=point->cluster;f->anchor=point->anchor;
        f->power=point->power;f->span=point->span;s->seek_reuses++;
    }
    return r;
}
fs_result st_close(st_service *s,uint32_t h){st_slot *p=lookup(s,h);if(!p)return FS_RANGE;p->live=false;return FS_OK;}

/* Never call the block backend from a speculative scan. The copied volume
 * owns its own sector scratch and the copied file owns its FAT traversal. */
static bool fetch_cached(void *p,uint64_t lba,uint8_t out[512]){
    st_service *s=p;
    if(!s->online||s->fault||lba>=s->sectors)return false;
    unsigned avail;const uint8_t *src=resident_ptr(s,lba,&avail);
    if(!src)return false;
    copy_bytes(out,src,512u);return true;
}
static unsigned cached_span(st_service *,const fs_file *,uint64_t,uint8_t *,unsigned);
bool st_read_cached_at(st_service *s,uint32_t h,uint64_t off,uint8_t *out,unsigned n){
    st_slot *p=lookup(s,h);
    if(!p||!out||!n||n>4096u||off>p->file.valid||n>p->file.valid-off)return false;
    uint64_t cb=(uint64_t)s->volume.spc*512u;
    if(!cb)return false;
    /* Bound FAT chain walking even when all FAT sectors are cached. */
    uint64_t first=off/cb,last=(off+n-1u)/cb;
    if(!p->file.contiguous&&(first<p->file.index||last-p->file.index>8u))return false;
    if(s->fault)return false;
    if(cached_span(s,&p->file,off,out,n)==n)return true;
    fs_volume v=s->volume;fs_file f=p->file;
    v.dev.ctx=s;v.dev.read=fetch_cached;f.v=&v;
    unsigned got=0;
    return !fs_seek(&f,off)&&!fs_read(&f,out,n,&got)&&got==n;
}

/* Record the first absent FAT or data sector. Never invoke demand I/O. */
static bool candidate_fetch(void *ctx,uint64_t lba,uint8_t out[512]){
    st_service *s=ctx;
    /* Keep one FAT sector while the asynchronous window switches back to
     * audio data. The mounted media is read-only until st_offline(). */
    if(s->fat_valid&&lba==s->fat_lba){
        copy_bytes(out,s->fat_sector,512u);
        return true;
    }
    if(fetch_cached(s,lba,out)){
        if(lba>=s->volume.fat&&lba<s->volume.heap){
            copy_bytes(s->fat_sector,out,512u);
            s->fat_lba=lba;s->fat_valid=true;
        }
        return true;
    }
    s->missing=true;s->missing_lba=lba;
    return false;
}
bool st_successor_cached(st_service *s,uint32_t h,uint64_t off,uint8_t *out,unsigned n){
    st_slot *p=lookup(s,h);
    if(!p||s->fault||!out||!n||off>=p->file.valid||n>p->file.valid-off)return false;
    if(p->file.contiguous)return st_read_cached_at(s,h,off,out,n);
    /* Callers split at sector boundaries, so retrying cannot rewind a
     * partially copied range. Retain Brent cycle state across cache misses. */
    if(n>512u-off%512u||!s->volume.spc)return false;
    uint64_t index=off/(512ull*s->volume.spc);
    fs_file *f=&s->candidate;
    if(f->v!=&s->volume||f->first!=p->file.first||f->size!=p->file.size||
       f->valid!=p->file.valid||index<f->index)*f=p->file;
    s->missing=false;s->missing_off=off;
    if(index<f->index||index-f->index>8u)return false;
    fs_volume v=s->volume;
    v.dev.ctx=s;v.dev.read=candidate_fetch;
    fs_file copy=*f;copy.v=&v;
    unsigned got=0;
    bool ok=!fs_seek(&copy,off)&&!fs_read(&copy,out,n,&got)&&got==n;
    if(ok||s->missing){copy.v=&s->volume;*f=copy;}
    return ok;
}

/* A separate two-line prefix store avoids displacing decoder/FAT LRU lines.
 * This is synchronous I/O, admitted by the player ONLY when output is idle. */
void st_prime_attach(st_service *s,uint8_t *cache){
    if(!s)return;
    for(unsigned i=0;i<ST_PRIME_LINES;i++)s->prime[i].valid=false;
    s->prime_cache=s->online?cache:0;
}
unsigned st_prime_entry(st_service *s,unsigned slot,const fs_entry *e){
    if(!s||!s->online||s->fault||!s->prime_cache||slot>=ST_PRIME_LINES||!e||!e->valid||!s->blocks)return ST_PRIME_SKIP;
    fs_file f;
    if(fs_open(&s->volume,e,&f))return ST_PRIME_SKIP;
    uint64_t lba=s->volume.heap+(uint64_t)(f.first-2u)*s->volume.spc;
    if(lba>=s->sectors)return ST_PRIME_SKIP;
    uint64_t base=lba-lba%s->blocks;
    unsigned n=s->sectors-base<s->blocks?(unsigned)(s->sectors-base):s->blocks;
    st_line *line=&s->prime[slot];
    if(line->valid&&line->base==base&&line->count==n)return ST_PRIME_SAME;
    line->valid=false;
    unsigned avail;const uint8_t *src=resident_ptr(s,base,&avail);
    uint8_t *dest=s->prime_cache+slot*ST_LINE_BYTES;
    unsigned result=ST_PRIME_CACHED;
    if(src&&avail>=n*512u)copy_bytes(dest,src,n*512u);
    else{
        s->commands++;s->prime_reads++;
        if(!s->read(s->ctx,base,n,dest)){s->fault=true;st_offline(s);return ST_PRIME_FAIL;}
        result=ST_PRIME_READ;
    }
    *line=(st_line){base,n,true};s->cache_generation++;return result;
}
/* Copy only resident bytes whose mapping is already established. Never follow
 * a FAT link speculatively; never cross valid-data or cluster boundaries. */
static unsigned cached_span(st_service *s,const fs_file *f,uint64_t off,uint8_t *out,unsigned n){
    if(off>=f->valid||!s->volume.spc)return 0;
    if(f->valid-off<n)n=(unsigned)(f->valid-off);
    uint64_t cb=(uint64_t)s->volume.spc*512u,index=off/cb,inside=off%cb;
    uint32_t cluster;
    if(f->contiguous){
        if(f->first<2u||f->first-2u>=s->volume.clusters||index>=s->volume.clusters-(f->first-2u))return 0;
        cluster=f->first+(uint32_t)index;
    }else{
        if(index!=f->index||f->cluster<2u||f->cluster-2u>=s->volume.clusters)return 0;
        cluster=f->cluster;
        if(cb-inside<n)n=(unsigned)(cb-inside);
    }
    uint64_t lba=s->volume.heap+(uint64_t)(cluster-2u)*s->volume.spc+inside/512u;
    unsigned skip=(unsigned)(inside%512u),done=0;
    while(done<n){
        unsigned avail;const uint8_t *p=resident_ptr(s,lba,&avail);
        if(!p||avail<=skip)break;
        unsigned take=avail-skip;if(take>n-done)take=n-done;
        copy_bytes(out+done,p+skip,take);done+=take;
        lba+=(skip+take)/512u;skip=(skip+take)%512u;
    }
    return done;
}
/* Large verified contiguous reads: copy resident spans directly instead of
 * traversing the logical file and copying every sector via volume.cache.
 * The existing fetch backend still serializes demand and async ownership.
 * This path is limited to valid data; sparse zero tails and FAT chains use
 * the established fs_read path. */
static bool contiguous_window(st_service *s,fs_file *f,uint64_t off,uint8_t *out,unsigned n){
    uint64_t cb=(uint64_t)s->volume.spc*512u;
    uint64_t lba=s->volume.heap+(uint64_t)(f->first-2u)*s->volume.spc+off/512u;
    unsigned skip=(unsigned)(off%512u),left=n;
    f->pos=off;
    while(left){
        unsigned avail;const uint8_t *src=resident_ptr(s,lba,&avail);
        if(!src){
            s->volume.cache_ok=false;
            if(!fetch(s,lba,s->volume.cache))return false;
            s->volume.cached=lba;s->volume.cache_ok=true;
            src=resident_ptr(s,lba,&avail);
            if(!src)return false;
        }else{
            s->hits++;
            for(unsigned i=0;i<ST_LINES;i++)if(s->line[i].valid&&lba>=s->line[i].base&&lba-s->line[i].base<s->line[i].count){touch(s,i);break;}
        }
        if(avail<=skip)return false;
        unsigned take=avail-skip;if(take>left)take=left;
        copy_bytes(out,src+skip,take);out+=take;left-=take;f->pos+=take;
        f->index=(f->pos-1u)/cb;f->cluster=f->first+(uint32_t)f->index;
        lba+=(skip+take)/512u;skip=(skip+take)%512u;
    }
    return true;
}
bool st_window_read(st_service *s,uint32_t h,st_window *w,uint64_t off,uint8_t *out,unsigned n){
    st_slot *p=lookup(s,h);
    if(!p||s->fault||!w||!out||!n||off>p->file.size||n>p->file.size-off)return false;
    if(w->owner!=s||w->handle!=h){w->owner=s;w->handle=h;w->count=0;}
    if(off>=w->off&&off-w->off<=w->count&&n<=w->count-(unsigned)(off-w->off)){
        copy_bytes(out,w->data+(unsigned)(off-w->off),n);s->window_hits++;return true;
    }
    /* Only large reads in an extent already bounded by fs_open qualify. */
    if(n>ST_WINDOW_BYTES&&p->file.contiguous&&off<p->file.valid&&n<=p->file.valid-off&&
       s->volume.spc&&p->file.first>=2u&&p->file.first-2u<s->volume.clusters&&
       (off+n-1u)/((uint64_t)s->volume.spc*512u)<s->volume.clusters-(p->file.first-2u)){
        s->window_demands++;
        bool ok=contiguous_window(s,&p->file,off,out,n);
        if(!ok)w->count=0;
        return ok;
    }
    /* Read ahead only from already cached, correctly mapped bytes. */
    if(n<=ST_WINDOW_BYTES){
        w->count=cached_span(s,&p->file,off,w->data,ST_WINDOW_BYTES);w->off=off;
        if(w->count>=n){copy_bytes(out,w->data,n);s->window_fills++;return true;}
    }
    unsigned got=0;s->window_demands++;
    if(st_seek(s,h,off)||st_read(s,h,out,n,&got)||got!=n){w->count=0;return false;}
    if(n<=ST_WINDOW_BYTES){
        w->count=cached_span(s,&p->file,off,w->data,ST_WINDOW_BYTES);w->off=off;
        if(w->count<n)w->count=0;else s->window_fills++;
    }
    return true;
}

void st_ahead_attach(st_service *s,uint8_t *cache){
    if(!s)return;
    for(unsigned i=0;i<ST_AHEAD_LINES;i++)s->ahead[i].valid=false;
    s->ahead_cache=s->online?cache:0;s->hires_runs=0;s->hires_owner=0;
}
bool st_ahead_copy(st_service *s,uint64_t base,unsigned n,uint8_t *out){
    if(!s||!s->online||s->fault||!out||!n||n>32u)return false;
    unsigned avail=0;const uint8_t *p=ahead_ptr(s,base,&avail);
    if(!p||avail<n*512u)return false;
    copy_bytes(out,p,n*512u);s->ahead_hits++;return true;
}
/* All ranges are bounded by the already mapped cluster (or validated contiguous extent).
 * The aligned cache line may include neighboring sectors, just like demand fetch.
 * Never use speculative FAT traversal or an unvalidated restored locator. */
static bool ahead_plan(st_service *s,const fs_file *f,unsigned slot,uint64_t *base,unsigned *n){
    if(!s->online||s->fault||!s->ahead_cache||!s->blocks||!s->volume.spc||!base||!n||f->pos>=f->valid)return false;
    uint64_t cb=(uint64_t)s->volume.spc*512u,index=f->pos/cb,inside=f->pos%cb,remaining=f->valid-f->pos;
    uint32_t cluster;
    if(f->contiguous){
        if(f->first<2u||f->first-2u>=s->volume.clusters||index>=s->volume.clusters-(f->first-2u))return false;
        cluster=f->first+(uint32_t)index;
        uint64_t extent=(uint64_t)(s->volume.clusters-(cluster-2u))*cb-inside;
        if(remaining>extent)remaining=extent;
    }else{
        if(index!=f->index||f->cluster<2u||f->cluster-2u>=s->volume.clusters)return false;
        cluster=f->cluster;
        if(remaining>cb-inside)remaining=cb-inside;
    }
    if(!remaining)return false;
    uint64_t first=s->volume.heap+(uint64_t)(cluster-2u)*s->volume.spc+inside/512u;
    if(first>=s->sectors)return false;
    uint64_t last=first+(inside%512u+remaining-1u)/512u;
    if(last>=s->sectors)last=s->sectors-1u;
    uint64_t line=first-first%s->blocks;
    /* Do not evict the current read-ahead line before it has been consumed. */
    if(slot==0&&s->ahead[0].valid&&s->ahead[0].base<=last&&s->ahead[0].base+s->ahead[0].count>first&&s->ahead[0].base<=line+2u*s->blocks)return false;
    for(unsigned i=0;i<(slot?1u:3u)&&line<=last;i++,line+=s->blocks){
        unsigned count=s->sectors-line<s->blocks?(unsigned)(s->sectors-line):s->blocks,avail=0;
        const uint8_t *p=resident_ptr(s,line,&avail);
        if(p&&avail>=count*512u)continue;
        *base=line;*n=count;return true;
    }
    return false;
}
bool st_ahead_plan_file(st_service *s,uint32_t h,uint64_t *base,unsigned *n){
    st_slot *p=lookup(s,h);return p&&ahead_plan(s,&p->file,0,base,n);
}
bool st_ahead_plan_entry_at(st_service *s,const fs_entry *e,uint64_t off,uint64_t *base,unsigned *n){
    fs_file f;
    if(!s||!s->online||!e||off>=e->valid||fs_open(&s->volume,e,&f))return false;
    /* Only service a miss produced by the same mounted file and offset. */
    if(!e->contiguous&&s->missing&&s->candidate.v==&s->volume&&
       s->candidate.first==e->first&&s->candidate.size==e->size&&
       s->candidate.valid==e->valid&&off==s->missing_off){
        if(!base||!n||!s->ahead_cache||!s->blocks||s->fault||s->missing_lba>=s->sectors)return false;
        unsigned avail;
        if(resident_ptr(s,s->missing_lba,&avail))return false;
        *base=s->missing_lba-s->missing_lba%s->blocks;
        *n=s->sectors-*base<s->blocks?(unsigned)(s->sectors-*base):s->blocks;
        return true;
    }
    f.pos=off;
    return ahead_plan(s,&f,1,base,n);
}
bool st_ahead_plan_entry(st_service *s,const fs_entry *e,uint64_t *base,unsigned *n){
    return st_ahead_plan_entry_at(s,e,0,base,n);
}

/* Contiguous exFAT extent, already validated by fs_open. Re-check physical
 * bounds here; never infer adjacency for a FAT chain. */
static bool hires_extent(st_service *s,uint32_t h,fs_file **file,uint64_t *first,uint64_t *last){
    st_slot *p=lookup(s,h);
    if(!p||s->fault||!s->ahead_cache||s->blocks!=32u||!s->volume.spc)return false;
    fs_file *f=&p->file;
    if(!f->contiguous||f->unbounded||f->first<2u||f->first-2u>=s->volume.clusters||!f->valid||f->pos>f->valid)return false;
    uint64_t cb=(uint64_t)s->volume.spc*512u;
    if(f->valid>(uint64_t)(s->volume.clusters-(f->first-2u))*cb)return false;
    uint64_t base=s->volume.heap+(uint64_t)(f->first-2u)*s->volume.spc;
    if(base>=s->sectors||(f->valid-1u)/512u>=s->sectors-base)return false;
    *file=f;*first=base;*last=base+(f->valid-1u)/512u;return true;
}
fs_result st_hires_prepare(st_service *s,uint32_t h){
    st_slot *p=lookup(s,h);
    if(!p||s->fault||!s->ahead_cache||s->blocks!=32u)return FS_RANGE;
    s->hires_owner=0;s->hires_runs=0;
    fs_file *f;uint64_t first,last;
    if(hires_extent(s,h,&f,&first,&last))return FS_OK;
    if(p->file.contiguous)return FS_RANGE;
    fs_result r=fs_map_runs(&p->file,s->hires_map,ST_HIRES_RUNS,ST_HIRES_MAX_CLUSTERS,&s->hires_runs);
    if(r||!s->online){s->hires_runs=0;return r?r:FS_IO;}
    s->hires_owner=h;return FS_OK;
}
static fs_file *hires_mapped(st_service *s,uint32_t h){
    st_slot *p=lookup(s,h);
    if(!p||s->fault||!s->ahead_cache||s->blocks!=32u||!s->volume.spc||p->file.contiguous||s->hires_owner!=h||!s->hires_runs)return 0;
    return &p->file;
}
/* Resolve logical position to physical sector and bytes left in the run. */
static bool hires_loc(st_service *s,const fs_file *f,uint64_t off,uint64_t *lba,uint64_t *remaining){
    if(off>=f->valid)return false;
    uint64_t cb=(uint64_t)s->volume.spc*512u,index=off/cb;
    unsigned lo=0,hi=s->hires_runs;
    while(lo+1u<hi){unsigned m=(lo+hi)/2u;if(s->hires_map[m].index<=index)lo=m;else hi=m;}
    const fs_run *r=&s->hires_map[lo];
    if(index<r->index||index-r->index>=r->count)return false;
    uint64_t inside=off-(uint64_t)r->index*cb;
    *lba=s->volume.heap+(uint64_t)(r->first-2u)*s->volume.spc+inside/512u;
    *remaining=(uint64_t)r->count*cb-inside;
    if(*remaining>f->valid-off)*remaining=f->valid-off;
    return *lba<s->sectors&&(*remaining-1u+off%512u)/512u<s->sectors-*lba;
}
bool st_hires_supported(st_service *s,uint32_t h){
    fs_file *f;uint64_t base,last;return hires_extent(s,h,&f,&base,&last)||hires_mapped(s,h)!=0;
}
static bool hires_mapped_plan(st_service *s,uint32_t h,unsigned *slot,uint64_t *base,unsigned *n){
    fs_file *f=hires_mapped(s,h);
    if(!f||f->pos>=f->valid)return false;
    uint64_t lines[ST_HIRES_LINES],off=f->pos;unsigned used=0;
    /* The logical horizon is the next eight distinct physical cache lines.
     * Bound the walk even if a corrupt/odd map repeatedly visits one line. */
    for(unsigned steps=0;off<f->valid&&used<ST_HIRES_LINES&&steps<ST_HIRES_LINES+ST_HIRES_RUNS;steps++){
        uint64_t lba,left;if(!hires_loc(s,f,off,&lba,&left))return false;
        uint64_t line=lba-lba%32u;unsigned j=0;
        while(j<used&&lines[j]!=line)j++;
        if(j==used)lines[used++]=line;
        uint64_t advance=(32u-lba%32u)*512u-off%512u;
        off+=advance<left?advance:left;
    }
    unsigned free_slot=ST_AHEAD_LINES;
    for(unsigned i=ST_AHEAD_NORMAL_LINES;i<ST_AHEAD_LINES;i++){
        st_line *l=&s->ahead[i];unsigned j=0;while(j<used&&lines[j]!=l->base)j++;
        if(!l->valid||j==used){free_slot=i;break;}
    }
    if(free_slot==ST_AHEAD_LINES)return false;
    for(unsigned i=0;i<used;i++){
        uint64_t line=lines[i];unsigned count=s->sectors-line<32u?(unsigned)(s->sectors-line):32u,avail=0;
        if(resident_ptr(s,line,&avail)&&avail>=count*512u)continue;
        *slot=free_slot;*base=line;*n=count;return true;
    }
    return false;
}
/* Find first missing aligned line in an eight-line sliding horizon. Keep
 * both the current line and all future lines in this horizon until consumed.
 * Slots 0/1 remain reserved for the original current/successor path. */
bool st_hires_plan(st_service *s,uint32_t h,unsigned *slot,uint64_t *base,unsigned *n){
    fs_file *f;uint64_t first,last;
    if(!slot||!base||!n)return false;
    if(!hires_extent(s,h,&f,&first,&last))return hires_mapped_plan(s,h,slot,base,n);
    if(f->pos==f->valid)return false;
    uint64_t cur=first+f->pos/512u,lo=cur-cur%32u;
    uint64_t hi=last-lo<32u*(ST_HIRES_LINES-1u)?last:lo+32u*(ST_HIRES_LINES-1u);
    unsigned free_slot=ST_AHEAD_LINES;
    for(unsigned i=ST_AHEAD_NORMAL_LINES;i<ST_AHEAD_LINES;i++){
        st_line *l=&s->ahead[i];
        if(!l->valid||l->base<lo||l->base>hi){free_slot=i;break;}
    }
    if(free_slot==ST_AHEAD_LINES)return false;
    for(uint64_t line=lo;line<=hi;line+=32u){
        unsigned count=s->sectors-line<32u?(unsigned)(s->sectors-line):32u,avail=0;
        if(resident_ptr(s,line,&avail)&&avail>=count*512u)continue;
        *slot=free_slot;*base=line;*n=count;return true;
    }
    return false;
}
/* Word-copy aligned spans without depending on libc or unaligned RV32
 * accesses. may_alias keeps the byte-backed PSRAM/SRAM objects legal. */
typedef uint32_t hires_alias_word __attribute__((may_alias));
static void hires_copy(uint8_t *d,const uint8_t *p,unsigned n){
    if(((uintptr_t)d&3u)==((uintptr_t)p&3u)){
        while(n&&((uintptr_t)d&3u)){*d++=*p++;n--;}
        while(n>=4u){*(hires_alias_word *)d=*(const hires_alias_word *)p;d+=4;p+=4;n-=4;}
    }
    copy_bytes(d,p,n);
}
/* Availability and copying use the same mapping. On miss there is no I/O,
 * no cursor advance, and no output modification. The exclusive owner core
 * keeps the cache stable between the validation and copying passes. */
static bool hires_span(st_service *s,uint32_t h,uint8_t *out,unsigned n,bool commit){
    fs_file *f;uint64_t first,last;
    bool contiguous=hires_extent(s,h,&f,&first,&last);
    if(!contiguous)f=hires_mapped(s,h);
    if(!n||!f||f->pos>f->valid||n>f->valid-f->pos)return false;
    for(unsigned pass=0;pass<(out?2u:1u);pass++){
        unsigned done=0;
        while(done<n){
            uint64_t off=f->pos+done,lba,left;
            if(contiguous){lba=first+off/512u;left=f->valid-off;if(lba>last)return false;}
            else if(!hires_loc(s,f,off,&lba,&left))return false;
            unsigned skip=(unsigned)(off%512u),avail=0;
            const uint8_t *p=resident_ptr(s,lba,&avail);
            if(!p||avail<=skip)return false;
            unsigned take=avail-skip;if(take>n-done)take=n-done;if(take>left)take=(unsigned)left;
            if(pass)hires_copy(out+done,p+skip,take);
            done+=take;
        }
    }
    if(commit){f->pos+=n;s->hits++;s->ahead_hits++;}
    return true;
}
bool st_hires_ready(st_service *s,uint32_t h,unsigned n){return hires_span(s,h,0,n,false);}
bool st_hires_read(st_service *s,uint32_t h,uint8_t *out,unsigned n){return out&&hires_span(s,h,out,n,true);}
