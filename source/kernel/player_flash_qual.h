#ifndef MYY_PLAYER_FLASH_QUAL_H
#define MYY_PLAYER_FLASH_QUAL_H
#include "player_journal.h"
/* Qualification lives outside both catalog banks and all four state sectors.
 * The persistent marker avoids wearing the scratch sectors on every boot.
 * Marker is written only after erase/program/readback/erase verification.
 * A torn or corrupt marker forces qualification again, never journal erasure. */
#define PFQ_SCRATCH PJ_BYTES
#define PFQ_MARKER (PJ_BYTES+PJ_SECTOR)
#define PFQ_REGION (PJ_BYTES+2u*PJ_SECTOR)
#define PFQ_WORDS 64u
#define PFQ_MAGIC 0x3251464du
static inline bool pfq_blank(const pj_io *io,unsigned base){
    uint8_t b[256];for(unsigned off=0;off<PJ_SECTOR;off+=sizeof b){
        if(!pj_read(io,base+off,b,sizeof b))return false;
        for(unsigned j=0;j<sizeof b;j++)if(b[j]!=0xffu)return false;
    }return true;
}
static inline void pfq_pattern(uint8_t p[PFQ_WORDS*4u]){
    for(unsigned i=0;i<PFQ_WORDS;i++)pj_put(p+i*4u,0x91c751adu^(i*0x9e3779b9u));
}
static inline void pfq_marker(uint8_t p[32]){
    pj_put(p,PFQ_MAGIC);pj_put(p+4,1u);pj_put(p+8,PFQ_REGION);pj_put(p+12,PJ_BYTES);
    pj_put(p+16,0xa159c34du);pj_put(p+20,~PFQ_MAGIC);pj_put(p+24,sd_crc32(p,24));pj_put(p+28,PJ_COMMIT);
}
static inline bool pfq_same(const uint8_t *a,const uint8_t *b,unsigned n){for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return false;return true;}
/* Returns 0 on failure, 1 on newly qualified, 2 on verified saved marker. */
static inline unsigned pfq_run(const pj_io *io){
    if(!io||io->size!=PFQ_REGION||!io->erase||!io->write)return 0;
    uint8_t expect[256],readback[256],marker[32];pfq_marker(marker);
    if(!pj_read(io,PFQ_MARKER,readback,sizeof marker))return 0;
    if(pfq_same(marker,readback,sizeof marker))return pfq_blank(io,PFQ_SCRATCH)?2u:0u;
    if(!io->erase(io->ctx,PFQ_SCRATCH,PJ_SECTOR)||!pfq_blank(io,PFQ_SCRATCH))return 0;
    pfq_pattern(expect);
    /* Exercise both the first and last program page of a sector. */
    for(unsigned off=0;off<PJ_SECTOR;off+=PJ_SECTOR-sizeof expect){
        if(!io->write(io->ctx,PFQ_SCRATCH+off,expect,sizeof expect)||!pj_read(io,PFQ_SCRATCH+off,readback,sizeof readback)||!pfq_same(expect,readback,sizeof expect))return 0;
    }
    if(!io->erase(io->ctx,PFQ_SCRATCH,PJ_SECTOR)||!pfq_blank(io,PFQ_SCRATCH)||!io->erase(io->ctx,PFQ_MARKER,PJ_SECTOR)||!pfq_blank(io,PFQ_MARKER))return 0;
    if(!io->write(io->ctx,PFQ_MARKER,marker,28)||!io->write(io->ctx,PFQ_MARKER+28,marker+28,4)||!pj_read(io,PFQ_MARKER,readback,sizeof marker)||!pfq_same(marker,readback,sizeof marker))return 0;
    return 1;
}
#endif
