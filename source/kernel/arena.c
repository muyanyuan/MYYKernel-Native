#include "arena.h"
/* All arithmetic is relative to a bounded, linker-owned backing object. */
bool mya_init(mya_arena *a,void *mem,uint32_t bytes){
    if(!a||!mem||!bytes||((uintptr_t)mem&(MYA_ALIGN-1u))||(bytes&(MYA_ALIGN-1u))||
       (uintptr_t)mem>UINTPTR_MAX-bytes)return false;
    *a=(mya_arena){0};a->base=mem;a->capacity=bytes;
    for(unsigned i=0;i<MYA_OWNERS;i++)a->quota[i]=bytes;
    return true;
}
bool mya_set_quota(mya_arena *a,mya_owner owner,uint32_t bytes){
    if(!a||!a->base||(unsigned)owner>=MYA_OWNERS||bytes>a->capacity||bytes<a->owner_used[owner])return false;
    a->quota[owner]=bytes;return true;
}
/* Return the closest live interval at/after pos (caller uses interval boundaries). */
static const mya_entry *next(const mya_arena *a,uint32_t pos){
    const mya_entry *best=0;
    for(unsigned i=0;i<MYA_SLOTS;i++){
        const mya_entry *e=&a->entry[i];
        if(e->bytes&&e->offset>=pos&&(!best||e->offset<best->offset))best=e;
    }
    return best;
}
bool mya_take(mya_arena *a,mya_owner owner,uint32_t bytes,uint32_t align,mya_handle *h,void **ptr){
    if(h)*h=(mya_handle){UINT32_MAX,0};
    if(ptr)*ptr=0;
    if(!a||!a->base)return false;
    if(!h||!ptr||(unsigned)owner>=MYA_OWNERS||!bytes||bytes>UINT32_MAX-(MYA_ALIGN-1u)||
       !align||(align&(align-1u))||align>4096u)goto fail;
    if(align<MYA_ALIGN)align=MYA_ALIGN;
    bytes=(bytes+MYA_ALIGN-1u)&~(MYA_ALIGN-1u);
    if(bytes>a->capacity-a->used||bytes>a->quota[owner]-a->owner_used[owner])goto fail;
    unsigned slot=MYA_SLOTS;
    for(unsigned i=0;i<MYA_SLOTS;i++)if(!a->entry[i].bytes&&a->entry[i].generation!=UINT32_MAX){slot=i;break;}
    if(slot==MYA_SLOTS)goto fail;
    uint32_t pos=0;
    for(unsigned n=0;n<=MYA_SLOTS;n++){
        const mya_entry *e=next(a,pos);uint32_t end=e?e->offset:a->capacity;
        uint32_t pad=(uint32_t)(0u-((uintptr_t)a->base+pos))&(align-1u);
        if(pad<=end-pos&&bytes<=end-pos-pad){
            mya_entry *d=&a->entry[slot];d->offset=pos+pad;d->bytes=bytes;d->owner=(uint32_t)owner;d->generation++;
            a->used+=bytes;a->owner_used[owner]+=bytes;a->live++;if(a->used>a->peak)a->peak=a->used;
            *h=(mya_handle){slot,d->generation};*ptr=a->base+d->offset;return true;
        }
        if(!e)break;
        pos=e->offset+e->bytes;
    }
fail:a->failures++;return false;
}
void *mya_ptr(mya_arena *a,mya_handle h){
    if(!a||!a->base||h.slot>=MYA_SLOTS||!h.generation)return 0;
    mya_entry *e=&a->entry[h.slot];return e->bytes&&e->generation==h.generation?a->base+e->offset:0;
}
bool mya_put(mya_arena *a,mya_handle h){
    if(!mya_ptr(a,h)){if(a&&a->base)a->bad_free++;return false;}
    mya_entry *e=&a->entry[h.slot];a->used-=e->bytes;a->owner_used[e->owner]-=e->bytes;a->live--;e->bytes=0;return true;
}
mya_stats mya_get_stats(const mya_arena *a){
    if(!a||!a->base)return (mya_stats){0};
    mya_stats s={a->capacity,a->used,a->capacity-a->used,0,a->peak,a->live,a->failures,a->bad_free};
    uint32_t pos=0;bool slot=false;
    for(unsigned i=0;i<MYA_SLOTS;i++)if(!a->entry[i].bytes&&a->entry[i].generation!=UINT32_MAX)slot=true;
    if(!slot)return s; /* metadata exhaustion: no allocatable block even if bytes remain */
    for(unsigned n=0;n<=MYA_SLOTS;n++){
        const mya_entry *e=next(a,pos);uint32_t end=e?e->offset:a->capacity;
        if(end-pos>s.largest)s.largest=end-pos;
        if(!e)break;
        pos=e->offset+e->bytes;
    }
    return s; /* largest is for 64-byte alignment, before owner quota */
}
