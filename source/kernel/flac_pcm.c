/* Native integer FLAC decoder, bounded subset of RFC 9639. */
#include "flac_pcm.h"
static unsigned be16(const uint8_t *p){return ((unsigned)p[0]<<8)|p[1];}
static unsigned be24(const uint8_t *p){return ((unsigned)p[0]<<16)|((unsigned)p[1]<<8)|p[2];}
static bool rate_ok(unsigned r){return r==32000||r==44100||r==48000||r==88200||r==96000||r==176400||r==192000||r==352800||r==384000;}
static unsigned crc8_byte(unsigned c,unsigned v){c^=v;for(unsigned i=0;i<8;i++)c=((c<<1)^((c&128u)?7u:0u))&255u;return c;}
/* pos is the end of the current input window. Avoid a 64-bit increment
 * and bounds subtraction on every compressed byte on RV32. */
static inline uint64_t position(const flac_decoder *d){return d->pos-(d->avail-d->used);}
static bool refill(flac_decoder *d){
    if(d->pos>=d->size){d->bad=true;return false;}
    uint64_t left=d->size-d->pos;unsigned n=left>FLAC_INPUT_BYTES?FLAC_INPUT_BYTES:(unsigned)left;
    if(!d->read(d->ctx,d->pos,d->input,n)){d->bad=d->io=true;return false;}
    d->used=0;d->avail=n;d->pos+=n;return true;
}
static inline unsigned next_byte(flac_decoder *d){
    if(d->bad)return 0;
    if(d->frame_bytes>=(d->frame_limit?d->frame_limit:262144u)){d->bad=true;return 0;}
    if(d->used==d->avail&&!refill(d))return 0;
    unsigned v=d->input[d->used++];d->frame_bytes++;
    d->crc16=((d->crc16<<8)^d->table[((d->crc16>>8)^v)&255u])&65535u;
    if(d->header)d->crc8=crc8_byte(d->crc8,v);
    return v;
}
/* Two-byte non-reflected FLAC CRC16 (polynomial 0x8005). Independent
 * lookups remove the dependency between adjacent byte updates. */
static const uint16_t crc16_pair_hi[256]={
    0x0000,0x8603,0x8c03,0x0a00,0x9803,0x1e00,0x1400,0x9203,0xb003,0x3600,0x3c00,0xba03,0x2800,0xae03,0xa403,0x2200,
    0xe003,0x6600,0x6c00,0xea03,0x7800,0xfe03,0xf403,0x7200,0x5000,0xd603,0xdc03,0x5a00,0xc803,0x4e00,0x4400,0xc203,
    0x4003,0xc600,0xcc00,0x4a03,0xd800,0x5e03,0x5403,0xd200,0xf000,0x7603,0x7c03,0xfa00,0x6803,0xee00,0xe400,0x6203,
    0xa000,0x2603,0x2c03,0xaa00,0x3803,0xbe00,0xb400,0x3203,0x1003,0x9600,0x9c00,0x1a03,0x8800,0x0e03,0x0403,0x8200,
    0x8006,0x0605,0x0c05,0x8a06,0x1805,0x9e06,0x9406,0x1205,0x3005,0xb606,0xbc06,0x3a05,0xa806,0x2e05,0x2405,0xa206,
    0x6005,0xe606,0xec06,0x6a05,0xf806,0x7e05,0x7405,0xf206,0xd006,0x5605,0x5c05,0xda06,0x4805,0xce06,0xc406,0x4205,
    0xc005,0x4606,0x4c06,0xca05,0x5806,0xde05,0xd405,0x5206,0x7006,0xf605,0xfc05,0x7a06,0xe805,0x6e06,0x6406,0xe205,
    0x2006,0xa605,0xac05,0x2a06,0xb805,0x3e06,0x3406,0xb205,0x9005,0x1606,0x1c06,0x9a05,0x0806,0x8e05,0x8405,0x0206,
    0x8009,0x060a,0x0c0a,0x8a09,0x180a,0x9e09,0x9409,0x120a,0x300a,0xb609,0xbc09,0x3a0a,0xa809,0x2e0a,0x240a,0xa209,
    0x600a,0xe609,0xec09,0x6a0a,0xf809,0x7e0a,0x740a,0xf209,0xd009,0x560a,0x5c0a,0xda09,0x480a,0xce09,0xc409,0x420a,
    0xc00a,0x4609,0x4c09,0xca0a,0x5809,0xde0a,0xd40a,0x5209,0x7009,0xf60a,0xfc0a,0x7a09,0xe80a,0x6e09,0x6409,0xe20a,
    0x2009,0xa60a,0xac0a,0x2a09,0xb80a,0x3e09,0x3409,0xb20a,0x900a,0x1609,0x1c09,0x9a0a,0x0809,0x8e0a,0x840a,0x0209,
    0x000f,0x860c,0x8c0c,0x0a0f,0x980c,0x1e0f,0x140f,0x920c,0xb00c,0x360f,0x3c0f,0xba0c,0x280f,0xae0c,0xa40c,0x220f,
    0xe00c,0x660f,0x6c0f,0xea0c,0x780f,0xfe0c,0xf40c,0x720f,0x500f,0xd60c,0xdc0c,0x5a0f,0xc80c,0x4e0f,0x440f,0xc20c,
    0x400c,0xc60f,0xcc0f,0x4a0c,0xd80f,0x5e0c,0x540c,0xd20f,0xf00f,0x760c,0x7c0c,0xfa0f,0x680c,0xee0f,0xe40f,0x620c,
    0xa00f,0x260c,0x2c0c,0xaa0f,0x380c,0xbe0f,0xb40f,0x320c,0x100c,0x960f,0x9c0f,0x1a0c,0x880f,0x0e0c,0x040c,0x820f,
};
static inline unsigned crc16_pair(const flac_decoder *d,unsigned c,unsigned a,unsigned b){
    return crc16_pair_hi[(c>>8)^a]^d->table[(c&255u)^b];
}
static inline unsigned crc16_one(const flac_decoder *d,unsigned c,unsigned b){
    return ((c<<8)^d->table[((c>>8)^b)&255u])&65535u;
}
static inline uint32_t get(flac_decoder *d,unsigned n){
    if(!n||d->bad)return 0;
    unsigned bits=d->bits;
    if(n<=bits){d->bits=bits-n;return (d->byte>>d->bits)&((1u<<n)-1u);}
    uint32_t v=d->byte&((1u<<bits)-1u);n-=bits;d->bits=0;
    /* Resident non-header fields need at most four new bytes. Consume
     * the whole field, including a partially used final byte, in one
     * bounds check and one cursor/CRC commit. On a refill or frame-limit
     * boundary the original reader preserves the exact error semantics. */
    if(!d->header){
        unsigned take=(n+7u)/8u,limit=d->frame_limit?d->frame_limit:262144u;
        if(take<=d->avail-d->used&&d->frame_bytes<=limit&&take<=limit-d->frame_bytes){
            const uint8_t *p=d->input+d->used;unsigned c=d->crc16;
            uint32_t w;
            switch(take){
            case 1:w=p[0];c=crc16_one(d,c,p[0]);break;
            case 2:w=((uint32_t)p[0]<<8)|p[1];c=crc16_pair(d,c,p[0],p[1]);break;
            case 3:w=((uint32_t)p[0]<<16)|((uint32_t)p[1]<<8)|p[2];c=crc16_one(d,crc16_pair(d,c,p[0],p[1]),p[2]);break;
            default:w=((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];c=crc16_pair(d,crc16_pair(d,c,p[0],p[1]),p[2],p[3]);break;
            }
            d->used+=take;d->frame_bytes+=take;d->crc16=c;
            unsigned extra=take*8u-n;d->bits=extra;d->byte=p[take-1u];
            return n==32u?w:(v<<n)|(w>>extra);
        }
    }
    while(n>=8u&&!d->bad){v=(v<<8)|next_byte(d);n-=8u;}
    if(n&&!d->bad){d->byte=next_byte(d);d->bits=8u-n;v=(v<<n)|(d->byte>>d->bits);}
    return v;
}
/* All signed fields in the supported subset have width <=31. */
static inline int32_t signval(uint32_t v,unsigned n){
    if(!n)return 0;
    uint32_t top=(uint32_t)1u<<(n-1u);
    return (int32_t)(v^top)-(int32_t)top;
}
static inline int32_t sg(flac_decoder *d,unsigned n){return signval(get(d,n),n);}
static inline bool fits(int64_t v,unsigned n){
    /* Modular unsigned interval check: no signed overflow even for a
     * malformed predictor. The interval [-b,b) maps to [0,2*b). */
    uint64_t b=UINT64_C(1)<<(n-1u);return (uint64_t)v+b<2u*b;
}
/* Byte width table: avoids compiler runtime CLZ on scalar RV32. */
static const uint8_t bit_width[256]={
    0,1,2,2,3,3,3,3,4,4,4,4,4,4,4,4,
    5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,
    6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,
    6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,6,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,7,
    8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
    8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
    8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
    8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
    8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
    8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
    8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
    8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,8,
};
static inline unsigned unary(flac_decoder *d){
    unsigned q=0;
    while(!d->bad){if(!d->bits){d->byte=next_byte(d);d->bits=8;}
        unsigned rem=d->byte&((1u<<d->bits)-1u);
        if(rem){unsigned width=bit_width[rem];q+=d->bits-width;d->bits=width-1u;return q;}
        q+=d->bits;d->bits=0;if(q>1048576u){d->bad=true;break;}}
    return 0;
}
static bool coded_number(flac_decoder *d,uint64_t *v){
    unsigned a=get(d,8),n=0;uint64_t x;
    if(a<128u){*v=a;return !d->bad;}
    for(unsigned m=128u;m&&(a&m);m>>=1)n++;
    if(n<2||n>7)return false;
    x=a&((1u<<(7u-n))-1u);
    for(unsigned i=1;i<n;i++){unsigned b=get(d,8);if((b&192u)!=128u)return false;x=(x<<6)|(b&63u);}
    unsigned min=n==2?7u:5u*n-4u;
    if(x<((uint64_t)1<<min)||d->bad)return false;
    *v=x;return true;
}
static inline bool rice_value(flac_decoder *d,unsigned k,int32_t *out){
    unsigned q;uint32_t r;
    /* Consume the already resident unary terminator once even when the
     * remainder straddles bytes. Do not repeat the table lookup in unary(). */
    unsigned bits=d->bits,rem=d->byte&((1u<<bits)-1u),width=bit_width[rem];
    if(width){
        q=bits-width;
        if(width>k){d->bits=width-1u-k;r=(rem>>d->bits)&((1u<<k)-1u);}
        else{d->bits=width-1u;r=get(d,k);}
    }else{q=unary(d);r=get(d,k);}
    if(q>(UINT32_MAX>>k))return false;
    uint32_t u=((uint32_t)q<<k)|r;*out=(int32_t)(u>>1)^-(int32_t)(u&1u);
    return !d->bad;
}
static bool residual(flac_decoder *d,int32_t *s,unsigned count,unsigned order){
    unsigned method=get(d,2),p=get(d,4);if(method>1)return false;
    unsigned parts=1u<<p;if(count%parts||count/parts<order)return false;
    unsigned step=count/parts,i=order,rb=4u+method,escape=(1u<<rb)-1u;
    for(unsigned part=0;part<parts&&!d->bad;part++){
        unsigned k=get(d,rb),end=(part+1u)*step;
        if(k==escape){unsigned width=get(d,5);if(!width){for(;i<end;i++)s[i]=0;}else for(;i<end&&!d->bad;i++)s[i]=sg(d,width);}
        else for(;i<end&&!d->bad;i++){
            /* Fuse unary terminator and remainder when both are already in the live byte. */
            if(!rice_value(d,k,&s[i]))return false;
        }
    }
    return !d->bad&&i==count;
}
/* FLAC predictors have <=32 terms, 15-bit coefficients and <=33-bit
 * samples, so their unshifted dot product is bounded by 2^52.
 * A legal shifted predictor plus a signed 32-bit residual must fit
 * <=33 bits. Reject impossible negative shifts BEFORE multiplication:
 * |prediction| > 2^33 cannot produce a legal sample for any residual.
 * This also proves the subsequent residual addition cannot overflow.
 * Positive shifts and fixed predictors already fit comfortably in int64. */
static inline bool wide_shift_predictor(int64_t *v,int shift){
    if(shift>=0){*v>>=shift;return true;}
    unsigned left=(unsigned)-shift;
    int64_t bound=INT64_C(8589934592)>>left;
    if(*v < -bound || *v > bound)return false;
    *v*=INT64_C(1)<<left;
    return true;
}
static unsigned narrow_verbatim(flac_decoder *d,int32_t *s,unsigned i,unsigned n,unsigned width){
        /* Aligned verbatim 16/24-bit samples are common at high rates.
         * Batch within the private input window, checking bounds once per
         * run. CRC is still updated for every consumed byte. Fall back to
         * the generic bit reader at a refill boundary or for other widths. */
        if(!d->bits&&(width==16u||width==24u)){
            unsigned bytes=width/8u,limit=d->frame_limit?d->frame_limit:262144u;
            while(i<n&&!d->bad){
                unsigned avail=d->avail-d->used;
                unsigned budget=d->frame_bytes<limit?limit-d->frame_bytes:0u;
                if(avail>budget)avail=budget;
                unsigned take=avail/bytes;if(take>n-i)take=n-i;
                if(!take){s[i++]=sg(d,width);continue;}
                const uint8_t *p=d->input+d->used;unsigned c=d->crc16;
                unsigned end=i+take;
                if(bytes==2u){
                    for(;i<end;i++,p+=2){
                        unsigned a=p[0],b=p[1];
                        c=crc16_pair(d,c,a,b);
                        s[i]=signval((a<<8)|b,16u);
                    }
                }else{
                    for(;i<end;i++,p+=3){
                        unsigned a=p[0],b=p[1],z=p[2];
                        c=crc16_pair(d,c,a,b);
                        c=((c<<8)^d->table[((c>>8)^z)&255u])&65535u;
                        s[i]=signval((a<<16)|(b<<8)|z,24u);
                    }
                }
                d->used+=take*bytes;d->frame_bytes+=take*bytes;d->crc16=c;
            }
        }
        for(;i<n&&!d->bad;i++)s[i]=sg(d,width);
    return i;
}
static bool subframe(flac_decoder *d,int32_t *s,unsigned n,unsigned width){
    if(get(d,1))return false;
    unsigned t=get(d,6),wasted=get(d,1)?unary(d)+1u:0;
    if(wasted>=width||d->bad)return false;
    width-=wasted;
    if(t==0){int32_t a=sg(d,width);for(unsigned i=0;i<n;i++)s[i]=a;}
    else if(t==1){
        if(narrow_verbatim(d,s,0,n,width)!=n)return false;
    }
    else{
        bool lpc=t>=32;unsigned order=lpc?t-31u:t>=8&&t<=12?t-8u:33u;
        if(order>32||order>n)return false;
        for(unsigned i=0;i<order;i++)s[i]=sg(d,width);
        int32_t coef[32];int shift=0;
        if(lpc){unsigned prec=get(d,4)+1u;if(prec==16)return false;shift=(int)sg(d,5);for(unsigned i=0;i<order;i++)coef[i]=sg(d,prec);}
        if(!residual(d,s,n,order))return false;
        /* Bound the entire dot product before choosing the RV32 fast path.
         * Each already reconstructed sample has been checked against width. */
        unsigned sum_abs=0;
        if(lpc)for(unsigned j=0;j<order;j++)sum_abs+=(unsigned)(coef[j]<0?-coef[j]:coef[j]);
        bool narrow=lpc&&shift>=0&&((uint64_t)sum_abs<<(width-1u))<=INT32_MAX;
        for(unsigned i=order;i<n;i++){
            int64_t v=0;
            if(narrow){
                int32_t acc=0;unsigned j=0;const int32_t *h=s+i;
                /* Every partial sum is bounded by sum_abs * max_sample. */
                for(;j+4u<=order;j+=4u){acc+=coef[j]*h[-1-(int)j];acc+=coef[j+1u]*h[-2-(int)j];acc+=coef[j+2u]*h[-3-(int)j];acc+=coef[j+3u]*h[-4-(int)j];}
                for(;j<order;j++)acc+=coef[j]*h[-1-(int)j];
                v=acc>>shift;
            }
            else if(lpc){for(unsigned j=0;j<order;j++)v+=(int64_t)coef[j]*s[i-j-1u];if(!wide_shift_predictor(&v,shift))return false;}
            else switch(order){case 0:break;case 1:v=s[i-1];break;case 2:v=2*s[i-1]-s[i-2];break;case 3:v=3*s[i-1]-3*s[i-2]+s[i-3];break;case 4:v=4*s[i-1]-6*s[i-2]+4*s[i-3]-s[i-4];break;default:return false;}
            v+=s[i];if(!fits(v,width))return false;s[i]=(int32_t)v;
        }
    }
    if(d->bad)return false;
    if(wasted)for(unsigned i=0;i<n;i++)s[i]=(int32_t)((int64_t)s[i]*((int64_t)1<<wasted));
    return true;
}
/* A 32-bit stream may use a 33-bit side channel. Only that channel needs
 * a wide plane; independent samples and final PCM remain int32_t. Keep
 * this path separate from the already-qualified 16/24-bit hot decoder. */
static int64_t sg_wide(flac_decoder *d,unsigned n){
    if(!n)return 0;
    if(n<32u)return sg(d,n);
    if(n==32u)return (int64_t)(int32_t)get(d,32u);
    unsigned hi=get(d,1);uint32_t lo=get(d,32u);
    return (int64_t)lo-(hi?((int64_t)1<<32u):0);
}
static inline int64_t wide_at(const int32_t *s,const int64_t *side,unsigned i){return side?side[i]:s[i];}
static inline void wide_put(int32_t *s,int64_t *side,unsigned i,int64_t v){if(side)side[i]=v;else s[i]=(int32_t)v;}
/* Batch aligned full-width verbatim PCM, updating the same CRC for each
 * consumed byte. Generic reader handles boundaries and 33-bit side data. */
static unsigned wide_verbatim(flac_decoder *d,int32_t *s,int64_t *side,unsigned i,unsigned end,unsigned width){
    if(width==32u&&!side&&!d->bits){
        unsigned limit=d->frame_limit?d->frame_limit:262144u;
        while(i<end&&!d->bad){
            unsigned avail=d->avail-d->used,budget=d->frame_bytes<limit?limit-d->frame_bytes:0u;
            if(avail>budget)avail=budget;
            unsigned take=avail/4u;if(take>end-i)take=end-i;
            if(!take){s[i++]=(int32_t)get(d,32u);continue;}
            const uint8_t *p=d->input+d->used;unsigned c=d->crc16,stop=i+take;
            for(;i<stop;i++,p+=4){
                unsigned x=p[0],y=p[1],z=p[2],w=p[3];
                c=crc16_pair(d,c,x,y);
                c=crc16_pair(d,c,z,w);
                s[i]=(int32_t)(((uint32_t)x<<24)|(y<<16)|(z<<8)|w);
            }
            d->used+=take*4u;d->frame_bytes+=take*4u;d->crc16=c;
        }
    }
    for(;i<end&&!d->bad;i++)wide_put(s,side,i,sg_wide(d,width));
    return i;
}
/* A narrow accumulator is legal only if every partial sum is bounded
 * by the coefficient L1 norm times the signed sample magnitude. */
static bool wide_lpc_narrow(const int32_t *coef,unsigned order,unsigned width,int shift){
    if(shift<0 || width>31u)return false;
    unsigned sum=0;for(unsigned j=0;j<order;j++)sum+=(unsigned)(coef[j]<0?-coef[j]:coef[j]);
    return ((uint64_t)sum<<(width-1u))<=INT32_MAX;
}
static inline int64_t wide_lpc_dot(const int32_t *s,const int64_t *side,unsigned i,const int32_t *coef,unsigned order,bool narrow,unsigned width){
    if(narrow){
        int32_t acc=0;
        if(side){for(unsigned j=0;j<order;j++)acc+=coef[j]*(int32_t)side[i-j-1u];}
        else{for(unsigned j=0;j<order;j++)acc+=coef[j]*s[i-j-1u];}
        return acc;
    }
    int64_t acc=0;
    if(side&&width<=32u){
        const int64_t *p=side+i;unsigned j=0;
        for(;j+4u<=order;j+=4u){
            acc+=(int64_t)coef[j]*(int32_t)p[-1-(int)j];acc+=(int64_t)coef[j+1u]*(int32_t)p[-2-(int)j];
            acc+=(int64_t)coef[j+2u]*(int32_t)p[-3-(int)j];acc+=(int64_t)coef[j+3u]*(int32_t)p[-4-(int)j];
        }
        for(;j<order;j++)acc+=(int64_t)coef[j]*(int32_t)p[-1-(int)j];
    }else if(side){
        /* Side samples have <=33 signed bits. Accumulate signed low
         * word products and a bounded high-word correction separately. */
        int32_t correction=0;
        const int64_t *p=side+i;
        for(unsigned j=0;j<order;j++){
            int64_t v=p[-1-(int)j];int32_t low=(int32_t)(uint32_t)v;
            int32_t high=(int32_t)(v>>32)+(low<0);
            acc+=(int64_t)coef[j]*low;
            if(__builtin_expect(high!=0,0))correction+=high>0?coef[j]:-coef[j];
        }
        acc+=(int64_t)correction*INT64_C(4294967296);
    }
    else{
        const int32_t *p=s+i;
        switch(order){
        case 1:return (int64_t)coef[0]*p[-1];
        case 2:return (int64_t)coef[0]*p[-1]+(int64_t)coef[1]*p[-2];
        case 3:return (int64_t)coef[0]*p[-1]+(int64_t)coef[1]*p[-2]+(int64_t)coef[2]*p[-3];
        case 4:return (int64_t)coef[0]*p[-1]+(int64_t)coef[1]*p[-2]+(int64_t)coef[2]*p[-3]+(int64_t)coef[3]*p[-4];
        default:{
            unsigned j=0;
            for(;j+4u<=order;j+=4u){
                acc+=(int64_t)coef[j]*p[-1-(int)j];acc+=(int64_t)coef[j+1u]*p[-2-(int)j];
                acc+=(int64_t)coef[j+2u]*p[-3-(int)j];acc+=(int64_t)coef[j+3u]*p[-4-(int)j];
            }
            for(;j<order;j++)acc+=(int64_t)coef[j]*p[-1-(int)j];
            break;
        }
        }
    }
    return acc;
}
/* Independent subframes already enforce their signed width. */
/* Each subframe already guarantees signed sample width. Independent
 * stereo needs no reconstruction. Correlated channels still range-check
 * the newly reconstructed channel before publishing a verified frame. */
static bool narrow_stereo(flac_decoder *d,unsigned ch,unsigned begin,unsigned end){
    int32_t *l=d->sample[0],*r=d->sample[1];const uint32_t bound=1u<<(d->info.bits-1u);
    if(d->info.channels==1){for(unsigned i=begin;i<end;i++)r[i]=l[i];return true;}
    switch(ch){
    case 8:for(unsigned i=begin;i<end;i++){int32_t x=l[i]-r[i];if((uint32_t)x+bound>=2u*bound)return false;r[i]=x;}break;
    case 9:for(unsigned i=begin;i<end;i++){int32_t x=l[i]+r[i];if((uint32_t)x+bound>=2u*bound)return false;l[i]=x;}break;
    case 10:for(unsigned i=begin;i<end;i++){int32_t mid=2*l[i]+(r[i]&1),a=(mid+r[i])>>1,b=(mid-r[i])>>1;if((uint32_t)a+bound>=2u*bound||(uint32_t)b+bound>=2u*bound)return false;l[i]=a;r[i]=b;}break;
    default:break;
    }
    return true;
}
static bool wide_stereo(flac_decoder *d,unsigned ch,unsigned begin,unsigned end){
    int32_t *l=d->sample[0],*r=d->sample[1];const int64_t *side=d->wide_side;
    if(d->info.channels==1){for(unsigned i=begin;i<end;i++)r[i]=l[i];return true;}
    switch(ch){
    case 8:for(unsigned i=begin;i<end;i++){int64_t x=(int64_t)l[i]-side[i];if(!fits(x,32u))return false;r[i]=(int32_t)x;}break;
    case 9:for(unsigned i=begin;i<end;i++){int64_t x=side[i]+r[i];if(!fits(x,32u))return false;l[i]=(int32_t)x;}break;
    case 10:for(unsigned i=begin;i<end;i++){int64_t x=side[i],half=x>>1,mid=l[i];int64_t a=mid+half+(x&1),b=mid-half;if(!fits(a,32u)||!fits(b,32u))return false;l[i]=(int32_t)a;r[i]=(int32_t)b;}break;
    default:break; /* independent stereo; both int32 planes already final */
    }
    return true;
}
static bool subframe_wide(flac_decoder *d,int32_t *s,int64_t *side,unsigned n,unsigned width){
    if(get(d,1))return false;
    unsigned t=get(d,6),wasted=get(d,1)?unary(d)+1u:0;
    if(wasted>=width||d->bad)return false;
    width-=wasted;
    if(t==0){int64_t v=sg_wide(d,width);for(unsigned i=0;i<n;i++)wide_put(s,side,i,v);}
    else if(t==1){if(wide_verbatim(d,s,side,0,n,width)!=n)return false;}
    else{
        bool lpc=t>=32u;unsigned order=lpc?t-31u:t>=8u&&t<=12u?t-8u:33u;
        if(order>32u||order>n)return false;
        for(unsigned i=0;i<order;i++)wide_put(s,side,i,sg_wide(d,width));
        int32_t coef[32];int shift=0;
        if(lpc){unsigned prec=get(d,4)+1u;if(prec==16u)return false;shift=sg(d,5);for(unsigned j=0;j<order;j++)coef[j]=sg(d,prec);}
        bool narrow=lpc&&wide_lpc_narrow(coef,order,width,shift);
        unsigned method=get(d,2),p=get(d,4);if(method>1u)return false;
        unsigned parts=1u<<p;if(n%parts||n/parts<order)return false;
        unsigned rb=4u+method,i=order,step=n/parts;
        /* Reconstruct immediately; do not store residuals in the output
         * plane until their corresponding prediction and range check pass. */
        for(unsigned part=0;part<parts&&!d->bad;part++){
            unsigned k=get(d,rb),end=(part+1u)*step;
            bool escape=k==((1u<<rb)-1u);unsigned raw=escape?get(d,5):0;
            for(;i<end&&!d->bad;i++){
                int32_t residual_value=0;
                if(escape)residual_value=sg(d,raw);else if(!rice_value(d,k,&residual_value))return false;
                int64_t pred=0;
                if(lpc){
                    /* <=32 terms, <=15-bit coefficients, <=33-bit samples:
                     * dot product fits int64 before the signed shift. */
                    pred=wide_lpc_dot(s,side,i,coef,order,narrow,width);
                    if(!wide_shift_predictor(&pred,shift))return false;
                }else switch(order){
                    case 0:break;
                    case 1:pred=wide_at(s,side,i-1u);break;
                    case 2:pred=2*wide_at(s,side,i-1u)-wide_at(s,side,i-2u);break;
                    case 3:pred=3*wide_at(s,side,i-1u)-3*wide_at(s,side,i-2u)+wide_at(s,side,i-3u);break;
                    case 4:pred=4*wide_at(s,side,i-1u)-6*wide_at(s,side,i-2u)+4*wide_at(s,side,i-3u)-wide_at(s,side,i-4u);break;
                    default:return false;
                }
                pred+=residual_value;if(!fits(pred,width))return false;wide_put(s,side,i,pred);
            }
        }
        if(i!=n)return false;
    }
    if(d->bad)return false;
    if(wasted)for(unsigned i=0;i<n;i++)wide_put(s,side,i,wide_at(s,side,i)*((int64_t)1<<wasted));
    return true;
}
static wav_result flac_open_impl(flac_decoder *d,wav_read_at read,void *ctx,uint64_t size,int32_t *l,int32_t *rr,int64_t *side,unsigned cap,wav_info *out){
    uint8_t h[34];if(!d||!read||!l||!rr||l==rr||!out||size<42||!cap)return WAV_RANGE;
    if(!read(ctx,0,h,4))return WAV_IO;
    if(h[0]!='f'||h[1]!='L'||h[2]!='a'||h[3]!='C')return WAV_UNSUPPORTED;
    uint64_t off=4;bool last=false;wav_info w={0};d->seektable=0;d->seekpoints=0;
    for(unsigned i=0;i<128&&!last;i++){
        if(off>size||size-off<4||off>16777216u)return WAV_FORMAT;
        if(!read(ctx,off,h,4))return WAV_IO;
        last=(h[0]&128u)!=0;unsigned type=h[0]&127u,n=be24(h+1);off+=4;
        if(n>size-off||type==127||(i==0&&(type!=0||n!=34))||(i&&type==0))return WAV_FORMAT;
        if(!i){if(!read(ctx,off,h,34))return WAV_IO;
            d->md5_present=false;for(unsigned j=0;j<16;j++){d->md5[j]=h[18+j];if(d->md5[j])d->md5_present=true;}
            d->min_block=be16(h);d->max_block=be16(h+2);d->max_frame_bytes=be24(h+7);d->frame_limit=0;w.rate=(be24(h+10)>>4);w.channels=((h[12]>>1)&7u)+1u;w.bits=(((h[12]&1u)<<4)|(h[13]>>4))+1u;
            w.frames=((uint64_t)(h[13]&15u)<<32)|((uint64_t)h[14]<<24)|((uint64_t)h[15]<<16)|((uint64_t)h[16]<<8)|h[17];
            if(d->min_block<16||d->max_block<d->min_block)return WAV_FORMAT;
            if(d->max_block>FLAC_BLOCK_MAX||d->max_block>cap||!rate_ok(w.rate)||w.channels>2||(w.bits!=16&&w.bits!=24&&!(side&&w.bits==32))||!w.frames||w.frames>UINT32_MAX)return WAV_UNSUPPORTED;
        }
        if(type==3&&n%18u==0&&!d->seektable){d->seektable=off;d->seekpoints=n/18u;}
        off+=n;
    }
    if(!last||off>=size||off>16777216u)return WAV_FORMAT;
    w.align=w.channels*(w.bits/8u);w.bytes=w.frames*w.align;w.offset=off;*out=w;d->info=w;
    d->sample[0]=l;d->sample[1]=rr;d->wide_side=side;d->read=read;d->ctx=ctx;d->size=size;d->pos=off;d->decoded=d->index=0;d->used=d->avail=d->bits=d->byte=d->frame_count=d->fixed_block=0;d->bad=d->io=false;d->retain_verified_tail=false;d->error_stage=0;d->trailing_bytes=0;
    d->table[0]=0;
    for(unsigned bit=1,v=0x8005u;bit<256u;bit<<=1,v=((v<<1)^((v&32768u)?0x8005u:0u))&65535u)
        for(unsigned i=0;i<bit;i++)d->table[bit+i]=(uint16_t)(d->table[i]^v);
    return WAV_OK;
}
wav_result flac_open(flac_decoder *d,wav_read_at read,void *ctx,uint64_t size,int32_t sample[2][FLAC_BLOCK_MAX],wav_info *out){
    if(!sample)return WAV_RANGE;
    return flac_open_impl(d,read,ctx,size,sample[0],sample[1],0,FLAC_BLOCK_MAX,out);
}
wav_result flac_open_wide(flac_decoder *d,wav_read_at read,void *ctx,uint64_t size,int32_t *l,int32_t *r,int64_t *side,unsigned cap,wav_info *out){
    if(!side)return WAV_RANGE;
    return flac_open_impl(d,read,ctx,size,l,r,side,cap,out);
}
static bool frame_header(flac_decoder *d,unsigned *st,unsigned *assign,unsigned *samples,bool *last){
    d->error_stage=1;d->frame_bytes=0;d->crc8=d->crc16=d->bits=0;d->header=true;
    if(get(d,15)!=0x7ffcu)return false;
    unsigned strategy=get(d,1),b=get(d,4),r=get(d,4),ch=get(d,4),depth=get(d,3);
    if(get(d,1)||!b||r==15||ch>10||depth==3)return false;
    if((ch<8?ch+1u:2u)!=d->info.channels)return false;
    static const unsigned widths[]={0,8,12,0,16,20,24,32};
    if(depth&&widths[depth]!=d->info.bits)return false;
    uint64_t number;if(!coded_number(d,&number))return false;
    unsigned count=b==1?192u:b<=5?576u<<(b-2u):b==6?get(d,8)+1u:b==7?get(d,16)+1u:256u<<(b-8u);
    static const unsigned rates[]={0,88200,176400,192000,8000,16000,22050,24000,32000,44100,48000,96000};
    unsigned rate=r<12?rates[r]:r==12?get(d,8)*1000u:r==13?get(d,16):get(d,16)*10u;
    if((r&&rate!=d->info.rate)||count>d->max_block||count>FLAC_BLOCK_MAX||count>d->info.frames-d->decoded)return false;
    bool final=count==d->info.frames-d->decoded;
    if(!final&&(count<d->min_block||(d->frame_limit&&count!=d->max_block)))return false;
    if(d->frame_count&&strategy!=d->strategy)return false;
    if(strategy?number!=d->decoded:number!=d->index)return false;
    if(!strategy&&d->frame_count&&(count>d->fixed_block||(!final&&count!=d->fixed_block)))return false;
    d->error_stage=2;unsigned c8=d->crc8;d->header=false;if(get(d,8)!=c8||d->bad)return false;
    *st=strategy;*assign=ch;*samples=count;*last=final;return true;
}
wav_result flac_frame(flac_decoder *d,unsigned *n){
    if(!d||!n||!d->read)return WAV_RANGE;
    *n=0;if(d->bad)return d->io?WAV_IO:WAV_FORMAT;
    if(d->decoded==d->info.frames)return position(d)==d->size?WAV_OK:WAV_FORMAT;
    unsigned strategy,ch,count;bool final;
    if(!frame_header(d,&strategy,&ch,&count,&final))goto invalid;
    unsigned w=d->info.bits;d->error_stage=3;
    if(w==32u){
        if(!d->wide_side||!subframe_wide(d,d->sample[0],ch==9?d->wide_side:0,count,w+(ch==9)))goto invalid;
        if(d->info.channels==2&&!subframe_wide(d,d->sample[1],ch==8||ch==10?d->wide_side:0,count,w+(ch==8||ch==10)))goto invalid;
    }else{
        if(!subframe(d,d->sample[0],count,w+(ch==9)))goto invalid;
        if(d->info.channels==2&&!subframe(d,d->sample[1],count,w+(ch==8||ch==10)))goto invalid;
    }
    d->error_stage=4;if(d->bits&&get(d,d->bits)!=0)goto invalid;
    unsigned c16=d->crc16;if(get(d,16)!=c16||d->bad)goto invalid;
    d->error_stage=5;
    if(w==32u){
        if(!wide_stereo(d,ch,0,count))goto invalid;
    }else if(!narrow_stereo(d,ch,0,count))goto invalid;
    d->error_stage=6;
    if(final&&position(d)!=d->size){
        if(!d->retain_verified_tail||position(d)>d->size)goto invalid;
        /* Frame CRC, numbering, sample range and declared count already passed.
         * Preserve PCM but expose trailing bytes as a distinct file warning. */
        d->trailing_bytes=d->size-position(d);
    }
    d->error_stage=0;
    if(!d->frame_count){d->strategy=strategy;d->fixed_block=count;}
    d->decoded+=count;d->index++;d->frame_count++;*n=count;return WAV_OK;
invalid:
    d->bad=true;return d->io?WAV_IO:WAV_FORMAT;
}

/* The hot continuous path stays unchanged. This state machine is used for
 * seek preroll, where yielding between bounded sample batches matters more
 * than the aligned verbatim fast path. A refill may still block on storage. */
enum {SL_HEADER=0,SL_SUB,SL_CONST,SL_VERBATIM,SL_RES_HEAD,SL_RES_PART,SL_RES_VALUES,SL_RECON,SL_WASTED,SL_NEXT,SL_CRC,SL_STEREO,SL_COMMIT};
/* Wide slice state uses the same transactional commit boundary as flac_frame.
 * Reconstruct each residual immediately, including 33-bit side samples; no
 * narrow intermediate stores. The caller owns private planes until done. */
static wav_result flac_wide_step(flac_decoder *d,flac_slice *z,unsigned budget,unsigned *n,bool *done){
    if(!d->wide_side){*done=true;return WAV_UNSUPPORTED;}
    if(d->bad)goto invalid;
    if(z->stage==SL_HEADER){
        if(d->decoded==d->info.frames){*done=true;return position(d)==d->size?WAV_OK:WAV_FORMAT;}
        if(!frame_header(d,&z->strategy,&z->ch,&z->count,&z->final))goto invalid;
        z->channel=0;z->stage=SL_SUB;d->error_stage=3;
    }
    unsigned work=budget;
    while(work&&!d->bad){
        int32_t *v=d->sample[z->channel];
        int64_t *side=(z->channel==0?z->ch==9:(z->ch==8||z->ch==10))?d->wide_side:0;
        switch(z->stage){
        case SL_SUB:{
            z->width=32u+(side!=0);
            if(get(d,1))goto invalid;
            z->type=get(d,6);z->wasted=get(d,1)?unary(d)+1u:0;
            if(z->wasted>=z->width||d->bad)goto invalid;
            z->width-=z->wasted;z->i=0;
            if(z->type==0){z->wide_constant=sg_wide(d,z->width);z->stage=SL_CONST;}
            else if(z->type==1)z->stage=SL_VERBATIM;
            else{
                bool lpc=z->type>=32u;z->order=lpc?z->type-31u:z->type>=8u&&z->type<=12u?z->type-8u:33u;
                if(z->order>32u||z->order>z->count)goto invalid;
                for(unsigned j=0;j<z->order;j++)wide_put(v,side,j,sg_wide(d,z->width));
                z->shift=0;
                if(lpc){unsigned prec=get(d,4)+1u;if(prec==16u)goto invalid;z->shift=sg(d,5);for(unsigned j=0;j<z->order;j++)z->coef[j]=sg(d,prec);}
                z->narrow=lpc&&wide_lpc_narrow(z->coef,z->order,z->width,z->shift);
                z->i=z->order;z->stage=SL_RES_HEAD;
            }
            work--;break;
        }
        case SL_CONST:case SL_VERBATIM:{
            unsigned take=z->count-z->i;if(take>work)take=work;
            unsigned end=z->i+take,old=z->i;
            if(z->stage==SL_CONST){for(;z->i<end;z->i++)wide_put(v,side,z->i,z->wide_constant);}
            else z->i=wide_verbatim(d,v,side,z->i,end,z->width);
            work-=z->i-old;
            if(z->i==z->count){z->i=0;z->stage=SL_WASTED;}break;
        }
        case SL_RES_HEAD:{
            unsigned method=get(d,2),p=get(d,4);if(method>1u)goto invalid;
            z->parts=1u<<p;if(z->count%z->parts||z->count/z->parts<z->order)goto invalid;
            z->step=z->count/z->parts;z->rb=4u+method;z->part=0;z->stage=SL_RES_PART;work--;break;
        }
        case SL_RES_PART:
            if(z->part==z->parts){if(z->i!=z->count)goto invalid;z->i=0;z->stage=SL_WASTED;break;}
            z->k=get(d,z->rb);z->end=(z->part+1u)*z->step;
            z->raw_width=z->k==((1u<<z->rb)-1u)?get(d,5):0;
            z->stage=SL_RES_VALUES;work--;break;
        case SL_RES_VALUES:{
            unsigned i=z->i,stop=z->end,order=z->order,width=z->width,k=z->k;
            bool escape=k==((1u<<z->rb)-1u),lpc=z->type>=32u,narrow=z->narrow;
            unsigned raw=z->raw_width;int shift=z->shift;
            unsigned take=stop-i;if(take>work)take=work;stop=i+take;
            const uint64_t bound=UINT64_C(1)<<(width-1u);
            unsigned limit=d->frame_limit?d->frame_limit:262144u;
            while(i<stop&&!d->bad){
                /* Resident register bit-buffer + bulk paired CRC16 for Rice partitions. */
                unsigned avail=d->avail-d->used;
                unsigned budget=d->frame_bytes<limit?limit-d->frame_bytes:0u;
                if(avail>budget)avail=budget;
                if(!escape&&!d->header&&k<=30u&&avail>=8u){
                    const uint8_t *p_start=d->input+d->used,*p=p_start,*p_limit=p_start+avail-8u;
                    uint64_t bb=d->bits?((uint64_t)(d->byte&((1u<<d->bits)-1u)))<<(64u-d->bits):0u;
                    unsigned nbits=d->bits;
                    bool fast_invalid=false;
                    for(;i<stop;i++){
                        if(nbits<=32u){
                            if(p>p_limit)break;
                            uint32_t w=((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
                            bb|=(uint64_t)w<<(32u-nbits);nbits+=32u;p+=4u;
                        }
                        unsigned top=(unsigned)(bb>>56),q;
                        if(__builtin_expect(top!=0,1)){
                            unsigned w=bit_width[top];q=8u-w;unsigned c=9u-w;bb<<=c;nbits-=c;
                        }else{
                            if(!(bb>>32))break;
                            q=0;
                            do{q+=8u;bb<<=8;nbits-=8u;top=(unsigned)(bb>>56);}while(!top);
                            unsigned w=bit_width[top];q+=8u-w;unsigned c=9u-w;bb<<=c;nbits-=c;
                        }
                        uint32_t r=0;
                        if(k){
                            if(nbits<k){
                                uint32_t w=((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
                                bb|=(uint64_t)w<<(32u-nbits);nbits+=32u;p+=4u;
                            }
                            r=(uint32_t)(bb>>(64u-k));bb<<=k;nbits-=k;
                        }
                        if(q>(UINT32_MAX>>k)){fast_invalid=true;break;}
                        uint32_t u=((uint32_t)q<<k)|r;
                        int32_t rv=(int32_t)(u>>1)^-(int32_t)(u&1u);
                        int64_t a=0;
                        if(lpc){
                            a=wide_lpc_dot(v,side,i,z->coef,order,narrow,width);
                            if(shift>=0)a>>=shift;
                            else if(!wide_shift_predictor(&a,shift)){fast_invalid=true;break;}
                        }else switch(order){
                            case 0:break;case 1:a=wide_at(v,side,i-1u);break;
                            case 2:a=2*wide_at(v,side,i-1u)-wide_at(v,side,i-2u);break;
                            case 3:a=3*wide_at(v,side,i-1u)-3*wide_at(v,side,i-2u)+wide_at(v,side,i-3u);break;
                            case 4:a=4*wide_at(v,side,i-1u)-6*wide_at(v,side,i-2u)+4*wide_at(v,side,i-3u)-wide_at(v,side,i-4u);break;
                            default:fast_invalid=true;break;
                        }
                        if(fast_invalid)break;
                        a+=rv;if((uint64_t)a+bound>=2u*bound){fast_invalid=true;break;}
                        wide_put(v,side,i,a);
                    }
                    unsigned back=nbits>>3;p-=back;nbits&=7u;
                    unsigned consumed=(unsigned)(p-p_start);
                    if(consumed){
                        unsigned c=d->crc16;const uint8_t *cp=p_start;unsigned rem=consumed;
                        while(rem>=4u){c=crc16_pair(d,c,cp[0],cp[1]);c=crc16_pair(d,c,cp[2],cp[3]);cp+=4u;rem-=4u;}
                        if(rem>=2u){c=crc16_pair(d,c,cp[0],cp[1]);cp+=2u;rem-=2u;}
                        if(rem)c=crc16_one(d,c,cp[0]);
                        d->crc16=c;d->used+=consumed;d->frame_bytes+=consumed;d->byte=p[-1];
                    }
                    d->bits=nbits;
                    if(fast_invalid)goto invalid;
                    if(i==stop)break;
                }
                int32_t rv=0;int64_t a=0;
                if(escape)rv=sg(d,raw);else if(!rice_value(d,k,&rv))goto invalid;
                if(lpc){
                    a=wide_lpc_dot(v,side,i,z->coef,order,narrow,width);
                    if(!wide_shift_predictor(&a,shift))goto invalid;
                }else switch(order){
                    case 0:break;case 1:a=wide_at(v,side,i-1u);break;
                    case 2:a=2*wide_at(v,side,i-1u)-wide_at(v,side,i-2u);break;
                    case 3:a=3*wide_at(v,side,i-1u)-3*wide_at(v,side,i-2u)+wide_at(v,side,i-3u);break;
                    case 4:a=4*wide_at(v,side,i-1u)-6*wide_at(v,side,i-2u)+4*wide_at(v,side,i-3u)-wide_at(v,side,i-4u);break;
                    default:goto invalid;
                }
                a+=rv;if((uint64_t)a+bound>=2u*bound)goto invalid;wide_put(v,side,i,a);
                i++;
            }
            work-=i-z->i;z->i=i;
            if(z->i==z->end){z->part++;z->stage=SL_RES_PART;}break;
        }
        case SL_WASTED:
            if(z->wasted)while(work&&z->i<z->count){wide_put(v,side,z->i,wide_at(v,side,z->i)*((int64_t)1<<z->wasted));z->i++;work--;}
            else z->i=z->count;
            if(z->i==z->count)z->stage=SL_NEXT;
            break;
        case SL_NEXT:
            if(z->channel==0&&d->info.channels==2){z->channel=1;z->stage=SL_SUB;}else z->stage=SL_CRC;break;
        case SL_CRC:{d->error_stage=4;if(d->bits&&get(d,d->bits)!=0)goto invalid;unsigned c=d->crc16;if(get(d,16)!=c||d->bad)goto invalid;d->error_stage=5;z->i=0;z->stage=SL_STEREO;work--;break;}
        case SL_STEREO:{
            unsigned take=z->count-z->i;if(take>work)take=work;
            if(d->info.channels==2u&&z->ch==1u){z->i=z->count;z->stage=SL_COMMIT;break;}
            if(!wide_stereo(d,z->ch,z->i,z->i+take))goto invalid;
            z->i+=take;work-=take;
            if(z->i==z->count)z->stage=SL_COMMIT;
            break;
        }
        case SL_COMMIT:
            d->error_stage=6;
            if(z->final&&position(d)!=d->size){if(!d->retain_verified_tail||position(d)>d->size)goto invalid;d->trailing_bytes=d->size-position(d);}
            d->error_stage=0;if(!d->frame_count){d->strategy=z->strategy;d->fixed_block=z->count;}
            d->decoded+=z->count;d->index++;d->frame_count++;*n=z->count;*done=true;z->stage=SL_HEADER;return WAV_OK;
        default:goto invalid;
        }
    }
    if(d->bad)goto invalid;
    return WAV_OK;
invalid:
    d->bad=true;z->stage=SL_HEADER;*done=true;return d->io?WAV_IO:WAV_FORMAT;
}
wav_result flac_frame_step(flac_decoder *d,flac_slice *z,unsigned budget,unsigned *n,bool *done){
    if(!d||!z||!n||!done||!d->read||!budget||budget>4096u)return WAV_RANGE;
    *n=0;*done=false;
    if(d->info.bits==32u)return flac_wide_step(d,z,budget,n,done);
    if(d->bad)goto invalid;
    if(z->stage==SL_HEADER){
        if(d->decoded==d->info.frames){*done=true;return position(d)==d->size?WAV_OK:WAV_FORMAT;}
        if(!frame_header(d,&z->strategy,&z->ch,&z->count,&z->final))goto invalid;
        z->channel=0;z->stage=SL_SUB;d->error_stage=3;
    }
    unsigned work=budget; /* charge samples and partition headers; metadata transitions are finite */
    while(work&&!d->bad){
        int32_t *v=d->sample[z->channel];
        switch(z->stage){
        case SL_SUB:{
            z->width=d->info.bits+(z->channel==0?z->ch==9:(z->ch==8||z->ch==10));
            if(get(d,1))goto invalid;
            z->type=get(d,6);z->wasted=get(d,1)?unary(d)+1u:0;
            if(z->wasted>=z->width||d->bad)goto invalid;
            z->width-=z->wasted;z->i=0;
            if(z->type==0){z->constant=sg(d,z->width);z->stage=SL_CONST;}
            else if(z->type==1)z->stage=SL_VERBATIM;
            else{
                bool lpc=z->type>=32;z->order=lpc?z->type-31u:z->type>=8&&z->type<=12?z->type-8u:33u;
                if(z->order>32||z->order>z->count)goto invalid;
                for(unsigned j=0;j<z->order;j++)v[j]=sg(d,z->width);
                z->shift=0;unsigned sum_abs=0;
                if(lpc){unsigned prec=get(d,4)+1u;if(prec==16)goto invalid;z->shift=(int)sg(d,5);for(unsigned j=0;j<z->order;j++){z->coef[j]=sg(d,prec);sum_abs+=(unsigned)(z->coef[j]<0?-z->coef[j]:z->coef[j]);}}
                z->narrow=lpc&&z->shift>=0&&((uint64_t)sum_abs<<(z->width-1u))<=INT32_MAX;
                z->i=z->order;z->stage=SL_RES_HEAD;
            }
            work--;break;
        }
        case SL_CONST:case SL_VERBATIM:
            {unsigned begin=z->i,take=z->count-begin;if(take>work)take=work;
            if(z->stage==SL_CONST){for(;z->i<begin+take;z->i++)v[z->i]=z->constant;}
            else z->i=narrow_verbatim(d,v,begin,begin+take,z->width);
            work-=z->i-begin;
            if(z->i==z->count){z->i=0;z->stage=SL_WASTED;}break;}
        case SL_RES_HEAD:{
            unsigned method=get(d,2),p=get(d,4);if(method>1)goto invalid;
            z->parts=1u<<p;if(z->count%z->parts||z->count/z->parts<z->order)goto invalid;
            z->step=z->count/z->parts;z->rb=4u+method;z->part=0;z->stage=SL_RES_PART;work--;break;
        }
        case SL_RES_PART:
            if(z->part==z->parts){if(z->i!=z->count)goto invalid;z->i=z->order;z->stage=SL_RECON;break;}
            z->k=get(d,z->rb);z->end=(z->part+1u)*z->step;
            z->raw_width=z->k==((1u<<z->rb)-1u)?get(d,5):0;
            z->stage=SL_RES_VALUES;work--;break;
        case SL_RES_VALUES:{
            unsigned take=z->end-z->i;if(take>work)take=work;
            unsigned i=z->i,end=i+take,k=z->k;
            if(k==((1u<<z->rb)-1u)){
                unsigned width=z->raw_width;
                if(!width){for(;i<end;i++)v[i]=0;}
                else for(;i<end&&!d->bad;i++)v[i]=sg(d,width);
            }else for(;i<end&&!d->bad;i++)if(!rice_value(d,k,&v[i]))goto invalid;
            work-=i-z->i;z->i=i;
            if(i==z->end){z->part++;z->stage=SL_RES_PART;}break;
        }
        case SL_RECON:
            while(work&&z->i<z->count){unsigned i=z->i;int64_t a=0;
                if(z->narrow){int32_t acc=0;unsigned j=0;const int32_t *h=v+i,*c=z->coef;unsigned order=z->order;
                    for(;j+4u<=order;j+=4u){acc+=c[j]*h[-1-(int)j];acc+=c[j+1u]*h[-2-(int)j];acc+=c[j+2u]*h[-3-(int)j];acc+=c[j+3u]*h[-4-(int)j];}
                    for(;j<order;j++)acc+=c[j]*h[-1-(int)j];
                    a=acc>>z->shift;}
                else if(z->type>=32){for(unsigned j=0;j<z->order;j++)a+=(int64_t)z->coef[j]*v[i-j-1u];if(!wide_shift_predictor(&a,z->shift))goto invalid;}
                else switch(z->order){case 0:break;case 1:a=v[i-1];break;case 2:a=2*v[i-1]-v[i-2];break;case 3:a=3*v[i-1]-3*v[i-2]+v[i-3];break;case 4:a=4*v[i-1]-6*v[i-2]+4*v[i-3]-v[i-4];break;default:goto invalid;}
                /* Bounded predictor guarantees signed residual addition fits int64. */
                a+=v[i];if(!fits(a,z->width))goto invalid;v[i]=(int32_t)a;z->i++;work--;
            }
            if(z->i==z->count){z->i=0;z->stage=SL_WASTED;}break;
        case SL_WASTED:
            if(z->wasted)while(work&&z->i<z->count){v[z->i]=(int32_t)((int64_t)v[z->i]*((int64_t)1<<z->wasted));z->i++;work--;}
            else z->i=z->count;
            if(z->i==z->count)z->stage=SL_NEXT;
            break;
        case SL_NEXT:
            if(z->channel==0&&d->info.channels==2){z->channel=1;z->stage=SL_SUB;}else z->stage=SL_CRC;break;
        case SL_CRC:{d->error_stage=4;if(d->bits&&get(d,d->bits)!=0)goto invalid;unsigned c=d->crc16;if(get(d,16)!=c||d->bad)goto invalid;d->error_stage=5;z->i=0;z->stage=SL_STEREO;work--;break;}
        case SL_STEREO:{
            unsigned take=z->count-z->i;if(take>work)take=work;
            if(d->info.channels==2u&&z->ch==1u){z->i=z->count;z->stage=SL_COMMIT;break;}
            if(!narrow_stereo(d,z->ch,z->i,z->i+take))goto invalid;
            z->i+=take;work-=take;
            if(z->i==z->count)z->stage=SL_COMMIT;
            break;
        }
        case SL_COMMIT:
            d->error_stage=6;
            if(z->final&&position(d)!=d->size){if(!d->retain_verified_tail||position(d)>d->size)goto invalid;d->trailing_bytes=d->size-position(d);}
            d->error_stage=0;if(!d->frame_count){d->strategy=z->strategy;d->fixed_block=z->count;}
            d->decoded+=z->count;d->index++;d->frame_count++;*n=z->count;*done=true;z->stage=SL_HEADER;return WAV_OK;
        default:goto invalid;
        }
    }
    if(d->bad)goto invalid;
    return WAV_OK;
invalid:
    d->bad=true;z->stage=SL_HEADER;*done=true;return d->io?WAV_IO:WAV_FORMAT;
}

bool flac_set_planes(flac_decoder *d,int32_t *l,int32_t *r,unsigned cap){
    if(!d||!d->read||!l||!r||l==r||d->frame_count||d->decoded||d->bad||cap<d->max_block||d->info.bits==32u)return false;
    d->sample[0]=l;d->sample[1]=r;return true;
}

static uint64_t be64(const uint8_t *p){uint64_t v=0;for(unsigned i=0;i<8;i++)v=(v<<8)|p[i];return v;}
wav_result flac_seek_point(flac_decoder *d,uint64_t target,unsigned *n){
    if(!d||!n||!d->seekpoints||target>=d->info.frames||!target)return WAV_RANGE;
    unsigned lo=0,hi=d->seekpoints;uint8_t b[18];
    while(lo<hi){unsigned mid=lo+(hi-lo)/2u;if(!d->read(d->ctx,d->seektable+(uint64_t)mid*18u,b,18))return WAV_IO;if(be64(b)<=target)lo=mid+1u;else hi=mid;}
    if(!lo)return WAV_RANGE;
    if(!d->read(d->ctx,d->seektable+(uint64_t)(lo-1u)*18u,b,18))return WAV_IO;
    uint64_t sample=be64(b),rel=be64(b+8);unsigned count=be16(b+16);
    if(!sample||sample>target||rel>=d->size-d->info.offset||!count||count>d->max_block)return WAV_RANGE;
    /* Establish actual blocking strategy from frame 0 if not yet decoded. */
    if(!d->frame_count){unsigned first;wav_result e=flac_frame(d,&first);if(e)return e;}
    if(!d->strategy&&(!d->fixed_block||sample%d->fixed_block))return WAV_FORMAT;
    d->trailing_bytes=0;d->decoded=sample;d->index=d->strategy?0:sample/d->fixed_block;d->pos=d->info.offset+rel;
    d->used=d->avail=d->bits=d->byte=0;d->bad=d->io=false;
    wav_result e=flac_frame(d,n);if(e)return e;
    return *n==count?WAV_OK:WAV_FORMAT;
}

/* Validate candidate metadata without touching live decoder/input planes.
 * Full flac_frame verification is still mandatory before exposing PCM. */
static bool seek_header(const flac_decoder *d,const uint8_t *b,unsigned len,uint64_t *sample,unsigned *count){
    if(len<6u||b[0]!=255u||(b[1]&254u)!=248u||(b[1]&1u)!=d->strategy)return false;
    unsigned block=b[2]>>4,r=b[2]&15u,ch=b[3]>>4,depth=(b[3]>>1)&7u;
    if(!block||r==15u||ch>10u||(b[3]&1u)||depth==3u||(ch<8u?ch+1u:2u)!=d->info.channels)return false;
    static const unsigned widths[]={0,8,12,0,16,20,24,32};if(depth&&widths[depth]!=d->info.bits)return false;
    unsigned p=4u,a=b[p++],n=0;uint64_t number=a;
    if(a>=128u){for(unsigned m=128u;m&&(a&m);m>>=1)n++;if(n<2u||n>7u||p+n-1u>=len)return false;
        number=a&((1u<<(7u-n))-1u);for(unsigned i=1;i<n;i++){unsigned c=b[p++];if((c&192u)!=128u)return false;number=(number<<6)|(c&63u);}
        if(number<((uint64_t)1<<(n==2u?7u:5u*n-4u)))return false;
    }
    unsigned k=block==1u?192u:block<=5u?576u<<(block-2u):block>=8u?256u<<(block-8u):0u;
    if(block==6u){if(p>=len)return false;k=(unsigned)b[p++]+1u;}
    if(block==7u){if(len-p<2u)return false;k=be16(b+p)+1u;p+=2u;}
    static const unsigned rates[]={0,88200,176400,192000,8000,16000,22050,24000,32000,44100,48000,96000};
    unsigned rate=r<12u?rates[r]:0u;
    if(r==12u){if(p>=len)return false;rate=(unsigned)b[p++]*1000u;}
    if(r==13u||r==14u){if(len-p<2u)return false;rate=be16(b+p)*(r==14u?10u:1u);p+=2u;}
    if(p>=len||(r&&rate!=d->info.rate)||!k||k>d->max_block)return false;
    unsigned c8=0;for(unsigned i=0;i<p;i++)c8=crc8_byte(c8,b[i]);if(c8!=b[p])return false;
    if(!d->strategy&&(!d->fixed_block||number>d->info.frames/d->fixed_block))return false;
    uint64_t q=d->strategy?number:number*d->fixed_block;
    if(q>=d->info.frames||k>d->info.frames-q)return false;
    bool final=k==d->info.frames-q;
    if((!final&&k<d->min_block)||(!d->strategy&&(k>d->fixed_block||(!final&&k!=d->fixed_block))))return false;
    *sample=q;*count=k;return true;
}
static wav_result seek_probe_range(flac_decoder *d,uint64_t target,unsigned *n,uint8_t *window,unsigned cap,bool after){
    if(!d||!n||!window||cap<64u||!d->frame_count||target>=d->info.frames||!target)return WAV_RANGE;
    uint64_t lo=after?position(d):d->info.offset,hi=d->size,best=0,best_sample=0;unsigned best_count=0;
    uint64_t min_sample=after?d->decoded:0;
    if(after&&(min_sample>target||lo>=hi))return WAV_RANGE;
    for(unsigned probe=0;probe<16u&&hi>lo;probe++){
        uint64_t mid=lo+(hi-lo)/2u,limit=hi-mid>131072u?mid+131072u:hi;
        bool found=false;uint64_t off=mid,sample=0;unsigned count=0;
        while(off<limit){unsigned bytes=d->size-off<cap?(unsigned)(d->size-off):cap;
            if(bytes<6u)break;
            if(!d->read(d->ctx,off,window,bytes))return WAV_IO;
            unsigned walk=bytes>16u?bytes-16u:bytes-5u;if((uint64_t)walk>limit-off)walk=(unsigned)(limit-off);
            for(unsigned i=0;i<walk;i++){if(window[i]==255u&&seek_header(d,window+i,bytes-i,&sample,&count)){off+=i;found=true;break;}}
            if(found)break;
            if(!walk)break;
            off+=walk;
        }
        if(!found||sample>target){hi=mid;continue;}
        if(sample<min_sample){lo=off+1u;continue;}
        if(!best||sample>best_sample){best=off;best_sample=sample;best_count=count;}
        if(target-sample<(uint64_t)d->max_block*4u)break;
        lo=off+1u;
    }
    if(!best||!best_sample)return WAV_RANGE;
    d->trailing_bytes=0;d->decoded=best_sample;d->index=d->strategy?0:best_sample/d->fixed_block;d->pos=best;
    d->used=d->avail=d->bits=d->byte=0;d->bad=d->io=false;
    wav_result e=flac_frame(d,n);if(e)return e;return *n==best_count?WAV_OK:WAV_FORMAT;
}

wav_result flac_seek_probe(flac_decoder *d,uint64_t target,unsigned *n,uint8_t *window,unsigned cap){
    return seek_probe_range(d,target,n,window,cap,false);
}
/* Only search after a fully verified table frame; RANGE leaves it intact. */
wav_result flac_seek_probe_after(flac_decoder *d,uint64_t target,unsigned *n,uint8_t *window,unsigned cap){
    return seek_probe_range(d,target,n,window,cap,true);
}

/* Boot qualification uses four tiny independent reference frames, never
 * touches storage, I2S or DAC, and never enables 32-bit analog playback. */
#ifndef ESP_PLATFORM
#include "flac_wide_fixture.h"
static bool wide_fixture_read(void *ctx,uint64_t off,uint8_t *out,unsigned n){
    if(off>sizeof(wide_fixture)||n>sizeof(wide_fixture)-off)return false;
    for(unsigned i=0;i<n;i++){
        uint64_t at=off+i;out[i]=wide_fixture[at];
        if(ctx&&at==sizeof(wide_fixture)-1u)out[i]^=1u;
    }
    return true;
}
bool flac_wide_selftest(flac_decoder *d){
    if(!d)return false;
    int32_t l[16],r[16];int64_t side[16];wav_info w;unsigned n;
    for(unsigned mode=0;mode<2u;mode++)for(unsigned corrupt=0;corrupt<2u;corrupt++){
        flac_slice z={0};
        if(flac_open_wide(d,wide_fixture_read,corrupt?d:0,sizeof(wide_fixture),l,r,side,16,&w)||w.bits!=32u||w.frames!=64u)return false;
        for(unsigned f=0;f<4u;f++){
            wav_result e;
            if(mode){bool done=false;unsigned steps=0;do{e=flac_frame_step(d,&z,7u,&n,&done);if(++steps>128u||(!done&&(n||d->decoded!=16u*f)))return false;}while(!e&&!done);}
            else e=flac_frame(d,&n);
            if(corrupt&&f==3u){if(e!=WAV_FORMAT||n||d->decoded!=48u||d->error_stage!=4u)return false;break;}
            if(e||n!=16u||d->decoded!=16u*(f+1u))return false;
            for(unsigned i=0;i<n;i++)if(l[i]!=(f&1u?INT32_MAX:INT32_MIN)||r[i]!=(f&1u?INT32_MIN:INT32_MAX))return false;
        }
        if(!corrupt&&(flac_frame(d,&n)||n))return false;
    }
    return true;
}

#endif
