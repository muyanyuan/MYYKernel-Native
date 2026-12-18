#ifndef MYY_PCM_CRC_FAST_H
#define MYY_PCM_CRC_FAST_H
#include <stdint.h>
#include <string.h>
#include "pcm_engine.h"
/* Same reflected ISO-HDLC polynomial and byte order as the reference. */
static inline void myy_crc_fast_init(uint32_t t[8][256]){
    myy_pcm_crc_init(t[0]);
    for(unsigned k=1;k<8;k++)for(unsigned j=0;j<256;j++){
        uint32_t c=t[k-1][j];t[k][j]=t[0][c&255u]^(c>>8);
    }
}
static inline uint32_t myy_crc_fast_word(const uint32_t t[8][256],uint32_t c,uint32_t w){
    c^=w;
    return t[3][c&255u]^t[2][(c>>8)&255u]^t[1][(c>>16)&255u]^t[0][c>>24];
}
/* Two little-endian words per dependency chain. */
static inline uint32_t myy_crc_fast_pair(const uint32_t t[8][256],uint32_t c,uint32_t a,uint32_t b){
    a^=c;
    return t[7][a&255u]^t[6][(a>>8)&255u]^t[5][(a>>16)&255u]^t[4][a>>24]^
           t[3][b&255u]^t[2][(b>>8)&255u]^t[1][(b>>16)&255u]^t[0][b>>24];
}
static inline uint32_t myy_crc_fast_block(const uint32_t t[8][256],const volatile uint32_t *p){
    uint32_t c=~0u;
    for(unsigned j=0;j<MYY_STREAM_WORDS;j+=2u)c=myy_crc_fast_pair(t,c,p[j],p[j+1u]);
    return ~c;
}
static inline uint32_t myy_crc_fast_bytes(const uint32_t t[8][256],uint32_t c,const uint8_t *p,unsigned n){
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    /* Raw PCM is normally aligned. Use defined alias-safe native loads;
     * __builtin_memcpy stays inlined even under -fno-builtin. */
    if(!((uintptr_t)p&3u)){
        while(n>=8u){
            uint32_t a,b;__builtin_memcpy(&a,__builtin_assume_aligned(p,4),4);__builtin_memcpy(&b,__builtin_assume_aligned(p+4,4),4);
            c=myy_crc_fast_pair(t,c,a,b);p+=8;n-=8;
        }
        while(n>=4u){
            uint32_t w;__builtin_memcpy(&w,__builtin_assume_aligned(p,4),4);
            c=myy_crc_fast_word(t,c,w);p+=4;n-=4;
        }
    }
#endif
    while(n>=4u){
        uint32_t w=(uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
        c=myy_crc_fast_word(t,c,w);p+=4;n-=4;
    }
    while(n--){c=t[0][(c^*p++)&255u]^(c>>8);}
    return c;
}
/* Advance a raw CRC state by exactly one full zero PCM block. The
 * transform is linear over GF(2); eight nibble tables cost 512 bytes.
 * Compute once before DMA starts, not in the producer. */
static inline void myy_crc_shift_init(uint32_t shift[8][16],const uint32_t t[8][256]){
    uint32_t basis[32];
    for(unsigned i=0;i<32;i++){
        uint32_t c=1u<<i;
        for(unsigned j=0;j<MYY_STREAM_WORDS;j+=2u)c=myy_crc_fast_pair(t,c,0,0);
        basis[i]=c;
    }
    for(unsigned i=0;i<8;i++)for(unsigned n=0;n<16;n++){
        uint32_t c=0;for(unsigned k=0;k<4;k++)if(n&(1u<<k))c^=basis[4*i+k];
        shift[i][n]=c;
    }
}
static inline uint32_t myy_crc_append_block(const uint32_t shift[8][16],uint32_t state,uint32_t block_crc){
    uint32_t c=state^~0u;
    return ~block_crc^shift[0][c&15u]^shift[1][(c>>4)&15u]^shift[2][(c>>8)&15u]^shift[3][(c>>12)&15u]^
        shift[4][(c>>16)&15u]^shift[5][(c>>20)&15u]^shift[6][(c>>24)&15u]^shift[7][c>>28];
}
/* Only full, byte-identical blocks may share the source and DMA expected
 * CRC. Retirement always independently scans the actual DMA buffer. */
static inline bool myy_crc_full_pair(const uint32_t t[8][256],const uint32_t shift[8][16],uint32_t *raw_crc,uint32_t *slot_crc,const uint8_t *raw,const uint32_t *slots,uint32_t *block_crc){
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if(*raw_crc==*slot_crc && memcmp(raw,slots,MYY_STREAM_WORDS*4u)==0){
        *block_crc=myy_crc_fast_block(t,slots);
        *raw_crc=myy_crc_append_block(shift,*raw_crc,*block_crc);
        *slot_crc=*raw_crc;return true;
    }
#endif
    return false;
}
/* Destination is unpublished, already independently retired. Compare raw and
 * slot words, compute the expected CRC, and copy in one loop. If equality
 * fails, leave CRC state untouched; the caller rewrites the unpublished slot
 * using its existing independent raw/slot fallback. Never publish here. */
static inline bool myy_crc_full_pair_copy(const uint32_t t[8][256],const uint32_t shift[8][16],
        uint32_t *raw_crc,uint32_t *slot_crc,const uint8_t *raw,const uint32_t *slots,
        volatile uint32_t *dst,uint32_t *block_crc){
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if(*raw_crc==*slot_crc&&!((uintptr_t)raw&3u)){
        const uint8_t *p=__builtin_assume_aligned(raw,4);
        uint32_t c=~0u,diff=0;
        for(unsigned j=0;j<MYY_STREAM_WORDS;j+=2u){
            uint32_t a=slots[j],b=slots[j+1u],r0,r1;
            __builtin_memcpy(&r0,p+4u*j,4);__builtin_memcpy(&r1,p+4u*j+4u,4);
            diff|=(a^r0)|(b^r1);
            c=myy_crc_fast_pair(t,c,a,b);
            dst[j]=a;dst[j+1u]=b;
        }
        if(!diff){
            *block_crc=~c;*raw_crc=myy_crc_append_block(shift,*raw_crc,*block_crc);
            *slot_crc=*raw_crc;return true;
        }
    }
#else
    (void)t;(void)shift;(void)raw_crc;(void)slot_crc;(void)raw;(void)slots;(void)dst;(void)block_crc;
#endif
    return false;
}
/* Equal input and initial state imply equal cumulative CRC. Verify the
 * actual raw/slot bytes before sharing work; DMA block CRC remains separate. */
static inline bool myy_crc_equal_pcm(const uint32_t t[8][256],uint32_t *raw_crc,uint32_t *slot_crc,const uint8_t *raw,const uint32_t *slots,unsigned bytes){
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if(*raw_crc==*slot_crc && memcmp(raw,slots,bytes)==0){
        *raw_crc=myy_crc_fast_bytes(t,*raw_crc,(const uint8_t *)slots,bytes);
        *slot_crc=*raw_crc;return true;
    }
#endif
    return false;
}
#endif
