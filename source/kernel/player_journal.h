#ifndef MYY_PLAYER_JOURNAL_H
#define MYY_PLAYER_JOURNAL_H
#include <stdint.h>
#include <stdbool.h>
#include "sd_native.h"
/* All offsets relative to a specifically provisioned data region. No direct
 * flash/SD addresses in this layer. Aligned append, commit header LAST. */
#define PJ_SECTOR 4096u
#define PJ_HEADER 32u
#define PJ_MAGIC 0x314a594du
#define PJ_COMMIT 0x54494d43u
#define PJ_LIBRARY 1u
#define PJ_STATE 2u
#define PJ_LIB_BANK 0x7d000u /* reserve final two sectors for port qualification */
#define PJ_STATE_BANK 0x1000u
#define PJ_STATE_BASE (2u*PJ_LIB_BANK)
#define PJ_BYTES (PJ_STATE_BASE+4u*PJ_STATE_BANK)
typedef struct {void *ctx; unsigned size; bool (*read)(void *,unsigned,void *,unsigned);bool (*erase)(void *,unsigned,unsigned);bool (*write)(void *,unsigned,const void *,unsigned);} pj_io;
typedef struct {unsigned base,span,seq,length,kind,id0,id1;uint32_t crc;bool valid;} pj_record;
typedef struct {const pj_io *io;pj_record r;unsigned pos;uint32_t crc;bool live;} pj_writer;
static inline uint32_t pj_get(const uint8_t *b){return (uint32_t)b[0]|(uint32_t)b[1]<<8|(uint32_t)b[2]<<16|(uint32_t)b[3]<<24;}
static inline void pj_put(uint8_t *b,uint32_t x){for(unsigned i=0;i<4;i++)b[i]=(uint8_t)(x>>(i*8u));}
static inline bool pj_bounds(const pj_io *i,unsigned off,unsigned n){return i&&i->read&&off<=i->size&&n<=i->size-off;}
static inline bool pj_read(const pj_io *i,unsigned off,void *p,unsigned n){return pj_bounds(i,off,n)&&i->read(i->ctx,off,p,n);}
static inline unsigned pj_slots(unsigned kind){return kind==PJ_LIBRARY?2u:kind==PJ_STATE?4u:0u;}
static inline unsigned pj_span(unsigned kind){return kind==PJ_LIBRARY?PJ_LIB_BANK:PJ_STATE_BANK;}
static inline unsigned pj_base(unsigned kind,unsigned slot){return (kind==PJ_LIBRARY?0u:PJ_STATE_BASE)+slot*pj_span(kind);}
static inline bool pj_newer(uint32_t a,uint32_t b){return a!=b&&(uint32_t)(a-b)<0x80000000u;}
static inline void pj_header(const pj_record *r,uint8_t h[PJ_HEADER]){
    pj_put(h,PJ_MAGIC);pj_put(h+4,r->kind);pj_put(h+8,r->seq);pj_put(h+12,r->id0);pj_put(h+16,r->id1);pj_put(h+20,r->length);pj_put(h+24,r->crc);pj_put(h+28,PJ_COMMIT);
}
static inline bool pj_check_ex(const pj_io *io,unsigned kind,unsigned slot,pj_record *out,bool *io_error){
    uint8_t h[PJ_HEADER],b[256];unsigned base=pj_base(kind,slot),span=pj_span(kind);*out=(pj_record){0};
    if(slot>=pj_slots(kind)||!pj_bounds(io,base,span)||!pj_read(io,base,h,sizeof h)){*io_error=true;return false;}
    if(pj_get(h)!=PJ_MAGIC||pj_get(h+4)!=kind||pj_get(h+28)!=PJ_COMMIT)return false;
    unsigned n=pj_get(h+20);if(!n||(n&3u)||n>span-PJ_HEADER)return false;
    uint32_t c=sd_crc32_update(~0u,h,24);
    for(unsigned k=0;k<n;){unsigned m=n-k>sizeof b?sizeof b:n-k;if(!pj_read(io,base+PJ_HEADER+k,b,m)){*io_error=true;return false;}c=sd_crc32_update(c,b,m);k+=m;}
    if(~c!=pj_get(h+24))return false;
    *out=(pj_record){base,span,pj_get(h+8),n,kind,pj_get(h+12),pj_get(h+16),pj_get(h+24),true};return true;
}
static inline bool pj_check(const pj_io *io,unsigned kind,unsigned slot,pj_record *out){bool e=false;return pj_check_ex(io,kind,slot,out,&e);}
static inline pj_record pj_scan(const pj_io *io,unsigned kind,uint32_t id0,uint32_t id1,bool match,bool *io_error){
    pj_record best={0},r;
    for(unsigned s=0;s<pj_slots(kind);s++)if(pj_check_ex(io,kind,s,&r,io_error)&&(!match||(r.id0==id0&&r.id1==id1))&&(!best.valid||pj_newer(r.seq,best.seq)))best=r;
    return *io_error?(pj_record){0}:best;
}
static inline pj_record pj_latest(const pj_io *io,unsigned kind,uint32_t id0,uint32_t id1,bool match){bool e=false;return pj_scan(io,kind,id0,id1,match,&e);}
static inline bool pj_begin(pj_writer *w,const pj_io *io,unsigned kind,uint32_t id0,uint32_t id1,unsigned length){
    *w=(pj_writer){0};unsigned span=pj_span(kind);if(!pj_slots(kind)||!io||!io->write||!io->erase||!length||(length&3u)||length>span-PJ_HEADER)return false;
    /* Choose slot after newest regardless of media. Preserve last committed slot. */
    bool io_error=false;pj_record old=pj_scan(io,kind,0,0,false,&io_error);if(io_error)return false;unsigned slot=old.valid?((old.base-pj_base(kind,0))/span+1u)%pj_slots(kind):0u;
    unsigned base=pj_base(kind,slot),n=(length+PJ_HEADER+PJ_SECTOR-1u)&~(PJ_SECTOR-1u);
    if(!pj_bounds(io,base,span)||!io->erase(io->ctx,base,n))return false;
    w->io=io;w->r=(pj_record){base,span,old.valid?old.seq+1u:1u,length,kind,id0,id1,0,false};
    uint8_t h[PJ_HEADER];pj_header(&w->r,h);w->crc=sd_crc32_update(~0u,h,24);w->live=true;return true;
}
static inline bool pj_append(pj_writer *w,const void *p,unsigned n){
    if(!w->live||!p||!n||(n&3u)||n>w->r.length-w->pos)return false;
    if(!w->io->write(w->io->ctx,w->r.base+PJ_HEADER+w->pos,p,n)){w->live=false;return false;}
    w->crc=sd_crc32_update(w->crc,p,n);w->pos+=n;return true;
}
static inline bool pj_finish(pj_writer *w){
    if(!w->live||w->pos!=w->r.length)return false;
    w->live=false;w->r.crc=~w->crc;uint8_t h[PJ_HEADER];pj_header(&w->r,h);
    /* Commit marker separate, only after header and payload. */
    if(!w->io->write(w->io->ctx,w->r.base,h,28)||!w->io->write(w->io->ctx,w->r.base+28,h+28,4))return false;
    pj_record r;unsigned slot=(w->r.base-pj_base(w->r.kind,0))/w->r.span;
    return pj_check(w->io,w->r.kind,slot,&r)&&r.seq==w->r.seq&&r.crc==w->r.crc;
}
static inline bool pj_payload(const pj_io *io,const pj_record *r,unsigned off,void *p,unsigned n){return r->valid&&off<=r->length&&n<=r->length-off&&pj_read(io,r->base+PJ_HEADER+off,p,n);}
#endif
