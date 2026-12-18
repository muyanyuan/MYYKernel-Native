#include "wav_pcm.h"
static unsigned le16(const uint8_t *p){return (unsigned)p[0]|((unsigned)p[1]<<8);}
static uint32_t le32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static unsigned be16(const uint8_t *p){return ((unsigned)p[0]<<8)|p[1];}
static uint32_t be32(const uint8_t *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
/* Pure-integer IEEE-754 float32 [-1.0,+1.0] -> signed 32-bit PCM (zero FPU). */
static uint32_t f32_to_s32(uint32_t u){
    uint32_t sign=u>>31,exp=(u>>23)&0xffu,mant=(u&0x7fffffu)|0x800000u;
    if(!exp)return 0u;
    int shift=(int)exp-127;
    if(shift<-31)return 0u;
    if(shift>=0)return sign?0x80000000u:0x7fffffffu;
    uint32_t mag=(uint32_t)(((uint64_t)mant<<8)>>(unsigned)(-shift));
    if(mag>0x7fffffffu)mag=0x7fffffffu;
    return sign?(uint32_t)(-(int32_t)mag):mag;
}
/* Decode 80-bit IEEE 754 extended float sample rate from AIFF COMM chunk. */
static uint32_t aiff_ext80_u32(const uint8_t b[10]){
    unsigned exp=(((unsigned)(b[0]&0x7fu))<<8)|b[1];
    uint32_t hi=be32(b+2);
    if(exp<16383u||exp>16383u+30u)return 0u;
    return hi>>(16383u+31u-exp);
}
static bool eq(const uint8_t *p,const char *s){for(unsigned i=0;i<4;i++)if(p[i]!=(uint8_t)s[i])return false;return true;}
static bool rate_ok(uint32_t r){return r==32000||r==44100||r==48000||r==88200||r==96000||r==176400||r==192000||r==352800||r==384000;}
wav_result wav_parse(wav_read_at read,void *ctx,uint64_t size,wav_info *out){
    uint8_t h[40];wav_info w={0};bool fmt=false,data=false;
    if(!read||!out||size<12)return WAV_RANGE;
    if(!read(ctx,0,h,12))return WAV_IO;
    if(!eq(h,"RIFF")||!eq(h+8,"WAVE"))return WAV_UNSUPPORTED;
    uint64_t end=(uint64_t)le32(h+4)+8;if(end>size||end<12)return WAV_FORMAT;
    uint64_t off=12;
    for(unsigned chunks=0;off<end&&chunks<4096;chunks++){
        if(end-off<8)return WAV_FORMAT;
        if(!read(ctx,off,h,8))return WAV_IO;
        uint32_t n=le32(h+4);uint64_t pos=off+8,next=pos+(uint64_t)n+(n&1u);
        if(next>end)return WAV_FORMAT;
        if(eq(h,"fmt ")){
            if(fmt||n<16)return WAV_FORMAT;
            unsigned len=n>=40?40:(unsigned)n;if(!read(ctx,pos,h,len))return WAV_IO;
            unsigned tag=le16(h);w.channels=le16(h+2);w.rate=le32(h+4);w.align=le16(h+12);w.bits=le16(h+14);
            if(tag==0xfffe){
                static const uint8_t pcm_guid[16]={1,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};
                static const uint8_t flt_guid[16]={3,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};
                if(n<40||le16(h+16)<22||(uint32_t)le16(h+16)+18u>n)return WAV_FORMAT;
                if(le16(h+18)!=w.bits)return WAV_UNSUPPORTED;
                bool is_p=true,is_f=true;
                for(unsigned i=0;i<16;i++){if(h[24+i]!=pcm_guid[i])is_p=false;if(h[24+i]!=flt_guid[i])is_f=false;}
                if(!is_p&&!(is_f&&w.bits==32))return WAV_UNSUPPORTED;
                w.is_float=is_f;
                uint32_t mask=le32(h+20);if(mask&&mask!=(w.channels==1?4u:3u))return WAV_UNSUPPORTED;
            }else if(tag==3&&w.bits==32){w.is_float=true;}
            else if(tag!=1)return WAV_UNSUPPORTED;
            if((w.channels!=1&&w.channels!=2)||(w.bits!=16&&w.bits!=24&&w.bits!=32)||!rate_ok(w.rate))return WAV_UNSUPPORTED;
            if(w.align!=w.channels*(w.bits/8)||le32(h+8)!=w.rate*w.align)return WAV_FORMAT;
            fmt=true;
        }else if(eq(h,"data")){
            if(data)return WAV_FORMAT;
            w.offset=pos;w.bytes=n;data=true;
        }
        off=next;
        if(fmt&&data){if(!w.bytes||w.bytes%w.align)return WAV_FORMAT;w.frames=w.bytes/w.align;*out=w;return WAV_OK;}
    }
    return WAV_FORMAT;
}
wav_result aiff_parse(wav_read_at read,void *ctx,uint64_t size,wav_info *out){
    uint8_t h[26];wav_info w={0};bool comm=false,ssnd=false;
    if(!read||!out||size<12)return WAV_RANGE;
    if(!read(ctx,0,h,12))return WAV_IO;
    if(!eq(h,"FORM")||!eq(h+8,"AIFF"))return WAV_UNSUPPORTED;
    uint64_t end=(uint64_t)be32(h+4)+8;if(end>size)end=size;
    uint64_t off=12;
    for(unsigned chunks=0;off+8<=end&&chunks<1024;chunks++){
        if(!read(ctx,off,h,8))return WAV_IO;
        uint32_t n=be32(h+4);uint64_t pos=off+8,next=pos+(uint64_t)n+(n&1u);
        if(next>end||next<=off)return WAV_FORMAT;
        if(eq(h,"COMM")){
            if(comm||n<18)return WAV_FORMAT;
            if(!read(ctx,pos,h,18))return WAV_IO;
            w.channels=be16(h);w.frames=be32(h+2);w.bits=be16(h+6);w.rate=aiff_ext80_u32(h+8);
            if((w.channels!=1&&w.channels!=2)||(w.bits!=16&&w.bits!=24&&w.bits!=32)||!rate_ok(w.rate)||!w.frames)return WAV_UNSUPPORTED;
            w.align=w.channels*(w.bits/8);w.big_endian=true;comm=true;
        }else if(eq(h,"SSND")){
            if(ssnd||n<8)return WAV_FORMAT;
            if(!read(ctx,pos,h,8))return WAV_IO;
            uint32_t data_off=be32(h);
            if(8u+data_off>n)return WAV_FORMAT;
            w.offset=pos+8u+data_off;w.bytes=n-8u-data_off;ssnd=true;
        }
        off=next;
        if(comm&&ssnd){
            uint64_t maxf=w.bytes/w.align;
            if(!maxf)return WAV_FORMAT;
            if(w.frames>maxf)w.frames=maxf;
            w.bytes=w.frames*w.align;*out=w;return WAV_OK;
        }
    }
    return WAV_FORMAT;
}
bool wav_unpack(const wav_info *w,const uint8_t *p,unsigned frames,uint32_t *out){
    if(!w||!p||!out||!frames||frames>256||(w->channels!=1&&w->channels!=2)||(w->bits!=16&&w->bits!=24&&w->bits!=32)||w->align!=w->channels*(w->bits/8))return false;
    if(w->big_endian){
        unsigned b=w->bits/8;
        for(unsigned i=0;i<frames;i++){
            uint32_t a=b==2?((uint32_t)be16(p)<<16):b==3?(((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)):be32(p);p+=b;
            uint32_t r=a;
            if(w->channels==2){r=b==2?((uint32_t)be16(p)<<16):b==3?(((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)):be32(p);p+=b;}
            out[2*i]=a;out[2*i+1]=r;
        }
        return true;
    }
    if(w->bits==32u){
        for(unsigned i=0;i<frames;i++){
            uint32_t a=le32(p);p+=4;
            uint32_t r=a;if(w->channels==2){r=le32(p);p+=4;}
            if(w->is_float){a=f32_to_s32(a);r=f32_to_s32(r);}
            out[2*i]=a;out[2*i+1]=r;
        }
        return true;
    }
    unsigned b=w->bits/8;
    for(unsigned i=0;i<frames;i++){
        uint32_t a=le16(p);if(b==3)a|=(uint32_t)p[2]<<16;p+=b;
        uint32_t r=a;if(w->channels==2){r=le16(p);if(b==3)r|=(uint32_t)p[2]<<16;p+=b;}
        out[2*i]=a<<(32-w->bits);out[2*i+1]=r<<(32-w->bits);
    }
    return true;
}
