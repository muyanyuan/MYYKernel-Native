#include "fs_ro.h"
static uint16_t u16(const uint8_t *p){return (uint16_t)(p[0]|p[1]<<8);}
static uint32_t u32(const uint8_t *p){return (uint32_t)u16(p)|((uint32_t)u16(p+2)<<16);}
static uint64_t u64(const uint8_t *p){return u32(p)|((uint64_t)u32(p+4)<<32);}
static bool eq(const uint8_t *a,const char *b,unsigned n){for(unsigned i=0;i<n;i++)if(a[i]!=(uint8_t)b[i])return false;return true;}
static bool bounds(uint64_t start,uint64_t n,uint64_t limit){return n&&start<limit&&n<=limit-start;}
static fs_result sector(fs_volume *v,uint64_t l){if(l>=v->dev.sectors)return FS_RANGE;if(v->cache_ok&&v->cached==l)return FS_OK;v->cache_ok=false;if(!v->dev.read(v->dev.ctx,l,v->cache))return FS_IO;v->cached=l;v->cache_ok=true;return FS_OK;}
static uint32_t crc_step(uint32_t c,const uint8_t *p,unsigned n){while(n--){c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^(0xedb88320u&-(c&1u));}return c;}
static uint32_t rot32(uint32_t c,uint8_t b){return ((c>>1)|(c<<31))+b;}
static uint16_t rot16(uint16_t c,uint8_t b){return (uint16_t)(((c>>1)|(c<<15))+b);}
static bool cluster_ok(const fs_volume *v,uint32_t c){return c>=2&&c-2<v->clusters;}
static fs_result volume_at(fs_volume *v,uint64_t base,uint64_t limit,unsigned partition){
    if(!bounds(base,limit,v->dev.sectors))return FS_RANGE;
    fs_result r=sector(v,base);if(r)return r;const uint8_t *b=v->cache;
    if(u16(b+510)!=0xaa55)return FS_FORMAT;
    uint64_t total,fat,heap,flen;uint32_t clusters,spc,root,serial;unsigned kind;
    if(eq(b+3,"EXFAT   ",8)){
        kind=2;unsigned shift=b[109],nf=b[110];uint16_t flags=u16(b+106);
        if(b[108]!=9||shift>16||nf<1||nf>2||(nf==1&&(flags&1))||u16(b+104)!=0x100)return FS_UNSUPPORTED;
        spc=1u<<shift;total=u64(b+72);fat=u32(b+80);flen=u32(b+84);heap=u32(b+88);clusters=u32(b+92);root=u32(b+96);serial=u32(b+100);
        if(fat<24||!flen||fat+flen*nf>heap)return FS_FORMAT;
        fat+=flen*(flags&1u);
        if(total<24||total>limit)return FS_FORMAT;
        uint32_t sum=0;
        for(unsigned s=0;s<11;s++){r=sector(v,base+s);if(r)return r;for(unsigned i=0;i<512;i++)if(s|| (i!=106&&i!=107&&i!=112))sum=rot32(sum,v->cache[i]);}
        r=sector(v,base+11);if(r)return r;for(unsigned i=0;i<512;i+=4)if(u32(v->cache+i)!=sum)return FS_FORMAT;
    }else{
        kind=1;spc=b[13];unsigned nf=b[16];uint32_t reserved=u16(b+14);flen=u32(b+36);total=u32(b+32);root=u32(b+44)&0x0fffffffu;serial=u32(b+67);
        if(u16(b+11)!=512||!spc||(spc&(spc-1))||spc>128||!reserved||nf<1||nf>2||u16(b+17)||u16(b+19)||u16(b+22)||!flen||u16(b+42))return FS_FORMAT;
        heap=(uint64_t)reserved+flen*nf;if(heap>=total)return FS_FORMAT;
        uint64_t count=(total-heap)/spc;if(count<65525||count>0x0ffffff5u)return FS_FORMAT;clusters=(uint32_t)count;
        unsigned active=(u16(b+40)&128)?(u16(b+40)&15):0;if(active>=nf)return FS_FORMAT;fat=reserved+flen*active;
    }
    if(!total||total>limit||!clusters||clusters>0xfffffff5u||heap>=total|| (uint64_t)clusters*spc>total-heap||root<2||root-2>=clusters||((uint64_t)clusters+2)*4>flen*512)return FS_FORMAT;
    v->base=base;v->total=total;v->fat=base+fat;v->heap=base+heap;v->clusters=clusters;v->spc=spc;v->root=root;v->serial=serial;v->kind=kind;v->partition=partition;return FS_OK;
}
static fs_result gpt(fs_volume *v){
    fs_result r=sector(v,1);if(r)return r;uint8_t *b=v->cache;
    if(!eq(b,"EFI PART",8)||u32(b+8)!=0x10000||u64(b+24)!=1)return FS_FORMAT;
    uint32_t sz=u32(b+12),want=u32(b+16),count=u32(b+80),esize=u32(b+84),arraycrc=u32(b+88);uint64_t table=u64(b+72),first=u64(b+40),last=u64(b+48);
    if(sz<92||sz>512||!count||count>128||esize!=128)return FS_UNSUPPORTED;
    if(first>last||last>=v->dev.sectors||!bounds(table,(count+3)/4,v->dev.sectors)||table<2||table+(count+3)/4>first)return FS_FORMAT;
    for(unsigned i=16;i<20;i++)b[i]=0;
    bool ok=(~crc_step(~0u,b,sz)==want);v->cache_ok=false;if(!ok)return FS_FORMAT;
    uint32_t crc=~0u;for(unsigned i=0;i<count;i+=4){r=sector(v,table+i/4);if(r)return r;unsigned n=count-i<4?count-i:4;crc=crc_step(crc,v->cache,n*128);}if(~crc!=arraycrc)return FS_FORMAT;
    for(unsigned i=0;i<count;i++){r=sector(v,table+i/4);if(r)return r;b=v->cache+128*(i%4);bool used=false;for(unsigned j=0;j<16;j++)used|=b[j]!=0;if(!used)continue;uint64_t lo=u64(b+32),hi=u64(b+40);if(lo<first||hi>last||hi<lo)return FS_FORMAT;r=volume_at(v,lo,hi-lo+1,i+1);if(r==FS_OK||r==FS_IO)return r;}
    return FS_FORMAT;
}
fs_result fs_mount(fs_volume *v,fs_device d){if(!v||!d.read||!d.sectors)return FS_RANGE;*v=(fs_volume){0};v->dev=d;fs_result r=sector(v,0);if(r)return r;bool ex=eq(v->cache+3,"EXFAT   ",8);r=volume_at(v,0,d.sectors,0);if(ex||r==FS_OK||r==FS_IO)return r;r=sector(v,0);if(r)return r;if(u16(v->cache+510)!=0xaa55)return FS_FORMAT;
    uint32_t lo[4],n[4];uint8_t type[4];for(unsigned i=0;i<4;i++){const uint8_t *e=v->cache+446+16*i;type[i]=e[4];lo[i]=u32(e+8);n[i]=u32(e+12);}for(unsigned i=0;i<4;i++)if(type[i]==0xee)return gpt(v);
    for(unsigned i=0;i<4;i++){if(type[i]==7||type[i]==0xb||type[i]==0xc||type[i]==0x1b||type[i]==0x1c){if(!lo[i]||!bounds(lo[i],n[i],d.sectors))return FS_FORMAT;r=volume_at(v,lo[i],n[i],i+1);if(r==FS_OK||r==FS_IO)return r;}}
    return FS_FORMAT;
}
static fs_result next_cluster(fs_file *f){fs_volume *v=f->v;uint32_t c;
    if(f->index+1>=v->clusters)return FS_CHAIN;
    if(f->contiguous)c=f->cluster+1;else{uint64_t off=(uint64_t)f->cluster*4;fs_result r=sector(v,v->fat+off/512);if(r)return r;c=u32(v->cache+off%512);if(v->kind==1)c&=0x0fffffff;if(c>=(v->kind==1?0x0ffffff8u:0xfffffff8u))return FS_END;}
    if(!cluster_ok(v,c)||c==f->anchor)return FS_CHAIN;
    if(++f->span==f->power){f->anchor=c;f->span=0;if(f->power<=0x7fffffffu)f->power*=2;}
    f->cluster=c;f->index++;return FS_OK;
}
static fs_result setup(fs_volume *v,fs_file *f,uint32_t first,uint64_t size,uint64_t valid,bool contiguous,bool unbounded){if(!v||!v->kind||valid>size)return FS_FORMAT;if((size||unbounded||first)&&!cluster_ok(v,first))return FS_CHAIN;uint64_t capacity=(uint64_t)v->clusters*v->spc*512;if(!unbounded&&(size>capacity||(contiguous&&size&&size>(uint64_t)(v->clusters-(first>=2?first-2:0))*v->spc*512)))return FS_RANGE;
    *f=(fs_file){.v=v,.first=first,.cluster=first,.anchor=first,.power=1,.size=size,.valid=valid,.contiguous=contiguous,.unbounded=unbounded};return FS_OK;}
fs_result fs_open(fs_volume *v,const fs_entry *e,fs_file *f){if(!e||e->dir)return FS_FORMAT;return setup(v,f,e->first,e->size,e->valid,e->contiguous,false);}
fs_result fs_seek(fs_file *f,uint64_t pos){if(!f||!f->v||f->unbounded||pos>f->size)return FS_RANGE;f->pos=pos;return FS_OK;}
fs_result fs_read(fs_file *f,uint8_t *dst,unsigned n,unsigned *got){if(!got)return FS_RANGE;*got=0;if(!f||!f->v||(!dst&&n))return FS_RANGE;fs_volume *v=f->v;uint64_t cb=(uint64_t)v->spc*512;
    while(n&&(f->unbounded||f->pos<f->size)){
        if(!f->unbounded&&f->pos>=f->valid){unsigned k=n;if(f->size-f->pos<k)k=(unsigned)(f->size-f->pos);for(unsigned i=0;i<k;i++)dst[i]=0;*got+=k;f->pos+=k;return FS_OK;}
        uint64_t index=f->pos/cb;if(index<f->index){f->cluster=f->anchor=f->first;f->index=f->span=0;f->power=1;}
        if(f->contiguous){if(index>=v->clusters||!cluster_ok(v,f->first)||index>v->clusters-(f->first-2)-1)return FS_CHAIN;f->cluster=f->first+(uint32_t)index;f->index=index;}else while(f->index<index){fs_result r=next_cluster(f);if(r)return r==FS_END&&!f->unbounded?FS_CHAIN:r;}
        if(!cluster_ok(v,f->cluster))return FS_CHAIN;
        uint64_t off=f->pos%cb,lba=v->heap+(uint64_t)(f->cluster-2)*v->spc+off/512;fs_result r=sector(v,lba);if(r)return r;
        unsigned start=(unsigned)(off%512),k=512-start;if(k>n)k=n;if(!f->unbounded&&f->valid-f->pos<k)k=(unsigned)(f->valid-f->pos);
        __builtin_memmove(dst,v->cache+start,k);
        dst+=k;n-=k;*got+=k;f->pos+=k;
    }return *got?FS_OK:FS_END;
}
/* Map from the first cluster, independently of the live read cursor. */
fs_result fs_map_runs(const fs_file *file,fs_run *runs,unsigned cap,unsigned max_clusters,unsigned *used){
    if(!used)return FS_RANGE;
    *used=0;
    if(!file||!file->v||!runs||!cap||file->contiguous||file->unbounded||!file->valid||file->valid!=file->size||!file->v->spc)return FS_RANGE;
    uint64_t cb=(uint64_t)file->v->spc*512u,need=(file->size-1u)/cb+1u;
    if(need>max_clusters||need>file->v->clusters)return FS_UNSUPPORTED;
    fs_file f=*file;f.cluster=f.anchor=f.first;f.index=f.span=0;f.power=1;
    unsigned n=0;
    for(uint32_t i=0;i<(uint32_t)need;i++){
        if(!cluster_ok(f.v,f.cluster))return FS_CHAIN;
        if(n&&f.cluster==(uint64_t)runs[n-1u].first+runs[n-1u].count)runs[n-1u].count++;
        else{if(n==cap)return FS_UNSUPPORTED;runs[n++]=(fs_run){f.cluster,1,i};}
        if(i+1u<need){fs_result r=next_cluster(&f);if(r)return r==FS_END?FS_CHAIN:r;}
    }
    /* Reject repeated clusters even if a short cycle escaped Brent before EOF. */
    for(unsigned i=0;i<n;i++)for(unsigned j=0;j<i;j++){
        uint64_t a=runs[i].first,b=runs[j].first;
        if(a<b+runs[j].count&&b<a+runs[i].count)return FS_CHAIN;
    }
    *used=n;return FS_OK;
}
fs_result fs_root(fs_volume *v,fs_dir *d){d->ordinal=0;return setup(v,&d->stream,v->root,0,0,false,true);}
fs_result fs_dir_open(fs_volume *v,const fs_entry *e,fs_dir *d){if(!e||!e->dir)return FS_FORMAT;d->ordinal=0;return setup(v,&d->stream,e->first,e->size,e->valid,e->contiguous,v->kind==1);}
static fs_result entry32(fs_dir *d,uint8_t *e){unsigned got;fs_result r=fs_read(&d->stream,e,32,&got);return r?r:got==32?FS_OK:FS_FORMAT;}
static void utf8(char *out,const uint16_t *s,unsigned n){unsigned j=0;for(unsigned i=0;i<n&&s[i]&&s[i]!=0xffff;i++){uint32_t c=s[i];if(c>=0xd800&&c<=0xdbff&&i+1<n&&s[i+1]>=0xdc00&&s[i+1]<=0xdfff){c=0x10000+((c-0xd800)<<10)+(s[++i]-0xdc00);}else if(c>=0xd800&&c<=0xdfff)c=0xfffd;if(c<32||c==127)c='?';if(c<128)out[j++]=(char)c;else if(c<2048){out[j++]=(char)(0xc0|(c>>6));out[j++]=(char)(0x80|(c&63));}else if(c<65536){out[j++]=(char)(0xe0|(c>>12));out[j++]=(char)(0x80|((c>>6)&63));out[j++]=(char)(0x80|(c&63));}else{out[j++]=(char)(0xf0|(c>>18));out[j++]=(char)(0x80|((c>>12)&63));out[j++]=(char)(0x80|((c>>6)&63));out[j++]=(char)(0x80|(c&63));}}out[j]=0;}
static unsigned shortsum(const uint8_t *e){unsigned c=0;for(unsigned i=0;i<11;i++)c=(((c&1)<<7)|(c>>1))+e[i],c&=255;return c;}
static fs_result fat_next(fs_dir *d,fs_entry *o){uint8_t e[32];for(;;){fs_result r=entry32(d,e);if(r)return r;if(!e[0])return FS_END;if(e[0]==0xe5){d->ordinal=0;continue;}if(e[11]==15){unsigned ord=e[0]&31;if(e[0]&64){d->ordinal=ord;d->checksum=e[13];for(unsigned i=0;i<260;i++)d->name[i]=0xffff;}if(!ord||ord>20||ord!=d->ordinal||e[13]!=d->checksum||e[12]||u16(e+26)){d->ordinal=0;continue;}static const uint8_t offsets[13]={1,3,5,7,9,14,16,18,20,22,24,28,30};for(unsigned i=0;i<13;i++)d->name[(ord-1)*13+i]=u16(e+offsets[i]);d->ordinal--;if(!d->ordinal)d->ordinal=32;continue;}
        if(e[11]&8||e[0]=='.'){d->ordinal=0;continue;}
        o->first=(((uint32_t)u16(e+20)<<16)|u16(e+26))&0x0fffffff;o->size=o->valid=u32(e+28);o->contiguous=false;o->dir=(e[11]&16)!=0;
        if(d->ordinal==32&&d->checksum==shortsum(e))utf8(o->name,d->name,255);else{unsigned j=0;for(unsigned i=0;i<8&&e[i]!=' ';i++)o->name[j++]=(e[i]>=32&&e[i]<127)?(char)e[i]:'?';if(e[8]!=' '){o->name[j++]='.';for(unsigned i=8;i<11&&e[i]!=' ';i++)o->name[j++]=(e[i]>=32&&e[i]<127)?(char)e[i]:'?';}o->name[j]=0;}d->ordinal=0;return FS_OK;}}
static fs_result ex_next(fs_dir *d,fs_entry *o){uint8_t e[32];for(;;){fs_result r=entry32(d,e);if(r)return r;if(!e[0])return FS_END;if(e[0]!=0x85){if((e[0]&0xa0)==0x80&&e[0]!=0x81&&e[0]!=0x82&&e[0]!=0x83)return FS_UNSUPPORTED;continue;}unsigned sec=e[1];uint16_t want=u16(e+2),sum=0;bool dir=(u16(e+4)&16)!=0;if(sec<2||sec>18)return FS_UNSUPPORTED;for(unsigned i=0;i<32;i++)if(i!=2&&i!=3)sum=rot16(sum,e[i]);r=entry32(d,e);if(r)return r;if(e[0]!=0xc0)return FS_FORMAT;for(unsigned i=0;i<32;i++)sum=rot16(sum,e[i]);unsigned len=e[3],flags=e[1];if(!len||sec!=1+(len+14)/15||(flags&~3u)||!(flags&1))return FS_FORMAT;o->valid=u64(e+8);o->first=u32(e+20);o->size=u64(e+24);o->dir=dir;o->contiguous=(flags&2)!=0;if(o->valid>o->size||(dir&&(!o->size||o->valid!=o->size||o->size%((uint64_t)d->stream.v->spc*512))))return FS_FORMAT;for(unsigned i=0;i<sec-1;i++){r=entry32(d,e);if(r)return r;if(e[0]!=0xc1)return FS_FORMAT;for(unsigned j=0;j<32;j++)sum=rot16(sum,e[j]);for(unsigned j=0;j<15;j++)d->name[i*15+j]=u16(e+2+2*j);}if(sum!=want)return FS_FORMAT;utf8(o->name,d->name,len);return FS_OK;}}
fs_result fs_next(fs_dir *d,fs_entry *o){if(!d||!o||!d->stream.v)return FS_RANGE;return d->stream.v->kind==1?fat_next(d,o):ex_next(d,o);}
