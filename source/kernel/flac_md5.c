/* MD5 for FLAC STREAMINFO integrity, not cryptographic authentication. */
#include "flac_md5.h"
#include <string.h>
static uint32_t load(const uint8_t *p){
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if(((uintptr_t)p&3u)==0){uint32_t v;memcpy(&v,__builtin_assume_aligned(p,4),4);return v;}
#endif
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static void transform_blocks(flac_md5 *m,const uint8_t *p,unsigned blocks){
    if(!blocks)return;
    uint32_t h0=m->h[0],h1=m->h[1],h2=m->h[2],h3=m->h[3];
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    bool aligned=((uintptr_t)p&3u)==0;
#endif
    do {
    /* GCC may_alias permits reading byte-backed PCM as aligned native
     * words without a second 64-byte stack copy. Unaligned and big-endian
     * inputs retain the explicit little-endian decode. */
    typedef uint32_t md5_word __attribute__((__may_alias__));
    md5_word words[16];const md5_word *x=words;
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if(aligned)x=(const md5_word *)__builtin_assume_aligned(p,4);
    else
#endif
    for(unsigned i=0;i<16;i++)words[i]=load(p+4*i);
    uint32_t a=h0,b=h1,c=h2,d=h3;
    /* Explicit constant rotates/indices; RV32 does not have a scalar rotate. */
#define STEP(a,b,c,d,f,g,k,r) do { uint32_t t=(a)+(f)+x[g]+(k); (a)=(b)+((t<<(r))|(t>>(32-(r)))); } while(0)
    STEP(a,b,c,d,(d^(b&(c^d))),0,0xd76aa478u,7);
    STEP(d,a,b,c,(c^(a&(b^c))),1,0xe8c7b756u,12);
    STEP(c,d,a,b,(b^(d&(a^b))),2,0x242070dbu,17);
    STEP(b,c,d,a,(a^(c&(d^a))),3,0xc1bdceeeu,22);
    STEP(a,b,c,d,(d^(b&(c^d))),4,0xf57c0fafu,7);
    STEP(d,a,b,c,(c^(a&(b^c))),5,0x4787c62au,12);
    STEP(c,d,a,b,(b^(d&(a^b))),6,0xa8304613u,17);
    STEP(b,c,d,a,(a^(c&(d^a))),7,0xfd469501u,22);
    STEP(a,b,c,d,(d^(b&(c^d))),8,0x698098d8u,7);
    STEP(d,a,b,c,(c^(a&(b^c))),9,0x8b44f7afu,12);
    STEP(c,d,a,b,(b^(d&(a^b))),10,0xffff5bb1u,17);
    STEP(b,c,d,a,(a^(c&(d^a))),11,0x895cd7beu,22);
    STEP(a,b,c,d,(d^(b&(c^d))),12,0x6b901122u,7);
    STEP(d,a,b,c,(c^(a&(b^c))),13,0xfd987193u,12);
    STEP(c,d,a,b,(b^(d&(a^b))),14,0xa679438eu,17);
    STEP(b,c,d,a,(a^(c&(d^a))),15,0x49b40821u,22);
    STEP(a,b,c,d,(c^(d&(b^c))),1,0xf61e2562u,5);
    STEP(d,a,b,c,(b^(c&(a^b))),6,0xc040b340u,9);
    STEP(c,d,a,b,(a^(b&(d^a))),11,0x265e5a51u,14);
    STEP(b,c,d,a,(d^(a&(c^d))),0,0xe9b6c7aau,20);
    STEP(a,b,c,d,(c^(d&(b^c))),5,0xd62f105du,5);
    STEP(d,a,b,c,(b^(c&(a^b))),10,0x02441453u,9);
    STEP(c,d,a,b,(a^(b&(d^a))),15,0xd8a1e681u,14);
    STEP(b,c,d,a,(d^(a&(c^d))),4,0xe7d3fbc8u,20);
    STEP(a,b,c,d,(c^(d&(b^c))),9,0x21e1cde6u,5);
    STEP(d,a,b,c,(b^(c&(a^b))),14,0xc33707d6u,9);
    STEP(c,d,a,b,(a^(b&(d^a))),3,0xf4d50d87u,14);
    STEP(b,c,d,a,(d^(a&(c^d))),8,0x455a14edu,20);
    STEP(a,b,c,d,(c^(d&(b^c))),13,0xa9e3e905u,5);
    STEP(d,a,b,c,(b^(c&(a^b))),2,0xfcefa3f8u,9);
    STEP(c,d,a,b,(a^(b&(d^a))),7,0x676f02d9u,14);
    STEP(b,c,d,a,(d^(a&(c^d))),12,0x8d2a4c8au,20);
    STEP(a,b,c,d,(b^c^d),5,0xfffa3942u,4);
    STEP(d,a,b,c,(a^b^c),8,0x8771f681u,11);
    STEP(c,d,a,b,(d^a^b),11,0x6d9d6122u,16);
    STEP(b,c,d,a,(c^d^a),14,0xfde5380cu,23);
    STEP(a,b,c,d,(b^c^d),1,0xa4beea44u,4);
    STEP(d,a,b,c,(a^b^c),4,0x4bdecfa9u,11);
    STEP(c,d,a,b,(d^a^b),7,0xf6bb4b60u,16);
    STEP(b,c,d,a,(c^d^a),10,0xbebfbc70u,23);
    STEP(a,b,c,d,(b^c^d),13,0x289b7ec6u,4);
    STEP(d,a,b,c,(a^b^c),0,0xeaa127fau,11);
    STEP(c,d,a,b,(d^a^b),3,0xd4ef3085u,16);
    STEP(b,c,d,a,(c^d^a),6,0x04881d05u,23);
    STEP(a,b,c,d,(b^c^d),9,0xd9d4d039u,4);
    STEP(d,a,b,c,(a^b^c),12,0xe6db99e5u,11);
    STEP(c,d,a,b,(d^a^b),15,0x1fa27cf8u,16);
    STEP(b,c,d,a,(c^d^a),2,0xc4ac5665u,23);
    STEP(a,b,c,d,(c^(b|~d)),0,0xf4292244u,6);
    STEP(d,a,b,c,(b^(a|~c)),7,0x432aff97u,10);
    STEP(c,d,a,b,(a^(d|~b)),14,0xab9423a7u,15);
    STEP(b,c,d,a,(d^(c|~a)),5,0xfc93a039u,21);
    STEP(a,b,c,d,(c^(b|~d)),12,0x655b59c3u,6);
    STEP(d,a,b,c,(b^(a|~c)),3,0x8f0ccc92u,10);
    STEP(c,d,a,b,(a^(d|~b)),10,0xffeff47du,15);
    STEP(b,c,d,a,(d^(c|~a)),1,0x85845dd1u,21);
    STEP(a,b,c,d,(c^(b|~d)),8,0x6fa87e4fu,6);
    STEP(d,a,b,c,(b^(a|~c)),15,0xfe2ce6e0u,10);
    STEP(c,d,a,b,(a^(d|~b)),6,0xa3014314u,15);
    STEP(b,c,d,a,(d^(c|~a)),13,0x4e0811a1u,21);
    STEP(a,b,c,d,(c^(b|~d)),4,0xf7537e82u,6);
    STEP(d,a,b,c,(b^(a|~c)),11,0xbd3af235u,10);
    STEP(c,d,a,b,(a^(d|~b)),2,0x2ad7d2bbu,15);
    STEP(b,c,d,a,(d^(c|~a)),9,0xeb86d391u,21);
#undef STEP
    h0+=a;h1+=b;h2+=c;h3+=d;p+=64u;
    }while(--blocks);
    m->h[0]=h0;m->h[1]=h1;m->h[2]=h2;m->h[3]=h3;
}
void flac_md5_init(flac_md5 *m){m->h[0]=0x67452301u;m->h[1]=0xefcdab89u;m->h[2]=0x98badcfeu;m->h[3]=0x10325476u;m->total=0;m->used=0;}
void flac_md5_update(flac_md5 *m,const uint8_t *p,unsigned n){
    m->total+=n;
    if(!n)return;
    if(m->used){
        unsigned take=64-m->used;if(take>n)take=n;
        memcpy(m->buf+m->used,p,take);m->used+=take;p+=take;n-=take;
        if(m->used!=64)return;
        transform_blocks(m,m->buf,1u);m->used=0;
    }
    unsigned blocks=n/64u;
    if(blocks){transform_blocks(m,p,blocks);unsigned bytes=blocks*64u;p+=bytes;n-=bytes;}
    if(n){memcpy(m->buf,p,n);m->used=n;}
}
void flac_md5_final(flac_md5 *m,uint8_t out[16]){
    uint64_t bits=m->total*8u;uint8_t pad[64]={0x80},len[8];
    unsigned n=m->used<56?56-m->used:120-m->used;
    flac_md5_update(m,pad,n);
    for(unsigned i=0;i<8;i++)len[i]=(uint8_t)(bits>>(8*i));
    flac_md5_update(m,len,8);
    for(unsigned i=0;i<16;i++)out[i]=(uint8_t)(m->h[i/4]>>(8*(i%4)));
}
