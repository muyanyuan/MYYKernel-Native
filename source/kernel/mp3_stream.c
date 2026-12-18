#include "mp3_stream.h"
wav_result mp3_parse_header(const uint8_t h[4],mp3_header *o){
    static const unsigned rates[3]={44100,48000,32000};
    /* Exact MPEG1 Layer III frame length before padding. Avoid a
     * variable integer divide on every verified index header. */
    static const uint16_t frame_bytes[3][15]={
        {0,104,130,156,182,208,261,313,365,417,522,626,731,835,1044},
        {0,96,120,144,168,192,240,288,336,384,480,576,672,768,960},
        {0,144,180,216,252,288,360,432,504,576,720,864,1008,1152,1440}
    };
    if(!h||!o)return WAV_RANGE;
    if(h[0]!=255||(h[1]&0xe0)!=0xe0)return WAV_FORMAT;
    if((h[1]&0x18)!=0x18||(h[1]&6)!=2)return WAV_UNSUPPORTED;
    unsigned b=h[2]>>4,r=(h[2]>>2)&3u;
    if(!b||b==15||r==3||(h[3]&3u)==2u)return WAV_UNSUPPORTED;
    *o=(mp3_header){frame_bytes[r][b]+((h[2]>>1)&1u),rates[r],(h[3]&0xc0)==0xc0?1u:2u,1152u};
    return o->bytes<=MYY_MP3_MAX_FRAME_BYTES?WAV_OK:WAV_FORMAT;
}
static uint32_t be32(const uint8_t *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
bool mp3_parse_gapless_hint(const uint8_t *buf,unsigned len,mp3_gapless_hint *out){
    if(!out)return false;
    *out=(mp3_gapless_hint){0};
    mp3_header h;if(!buf||len<4u||mp3_parse_header(buf,&h)||len<h.bytes)return false;
    unsigned off=4u+((buf[1]&1u)?0u:2u)+(h.channels==1u?17u:32u);
    if(h.bytes<off+8u)return false;
    const uint8_t *x=buf+off;
    if(!((x[0]=='X'&&x[1]=='i'&&x[2]=='n'&&x[3]=='g')||(x[0]=='I'&&x[1]=='n'&&x[2]=='f'&&x[3]=='o')))return false;
    uint32_t flags=be32(x+4);if((flags&~15u)||!(flags&1u))return false;
    off+=8u;
    if(h.bytes-off<4u)return false;
    uint32_t frames=be32(buf+off);off+=4u;
    if(flags&2u)off+=4u;
    if(flags&4u)off+=100u;
    if(flags&8u)off+=4u;
    if(off>h.bytes||h.bytes-off<36u)return false;
    const uint8_t *l=buf+off;
    if(l[0]!='L'||l[1]!='A'||l[2]!='M'||l[3]!='E')return false;
    unsigned delay=((unsigned)l[21]<<4)|(l[22]>>4),padding=((unsigned)(l[22]&15u)<<8)|l[23];
    if(!frames||frames>MYY_MP3_MAX_SCAN_BYTES/96u||(uint64_t)delay+padding>=(uint64_t)frames*1152u)return false;
    *out=(mp3_gapless_hint){frames,(uint16_t)delay,(uint16_t)padding,true};return true;
}
bool mp3_gapless_make_plan(const mp3_gapless_hint *hint,uint32_t physical_frames,mp3_gapless_plan *out){
    if(!out)return false;
    *out=(mp3_gapless_plan){0};
    if(!hint||!hint->valid||!hint->encoded_frames||
       hint->encoded_frames>MYY_MP3_MAX_SCAN_BYTES/96u||
       physical_frames!=hint->encoded_frames+1u||hint->padding<529u||
       hint->delay>4095u||hint->padding>4095u)return false;
    uint64_t begin=1152u+hint->delay+529u;
    uint64_t end=(uint64_t)physical_frames*1152u-(hint->padding-529u);
    if(begin>=end)return false;
    *out=(mp3_gapless_plan){begin,end,true};return true;
}
static wav_result scan_impl(wav_read_at rd,void *ctx,uint64_t size,mp3_stream *s,wav_info *info,uint8_t *window,unsigned capacity,mp3_scan_stats *stats,bool prefix,mp3_index *idx){
    uint8_t h[10];mp3_stream m={0};mp3_header f;
    uint64_t base=0;unsigned cached=0,tag_count=0;
    if(stats)*stats=(mp3_scan_stats){0};
    if(!window||capacity<4){window=0;capacity=0;}
    if(!rd||!s||!info||size<10||size>MYY_MP3_MAX_SCAN_BYTES)return WAV_RANGE;
    m.end=size;
    if(stats)stats->reads++;
    if(!rd(ctx,0,h,10))return WAV_IO;
    if(h[0]=='I'&&h[1]=='D'&&h[2]=='3'){
        if(h[3]<2||h[3]>4||h[4]==255||(h[6]|h[7]|h[8]|h[9])&128u)return WAV_FORMAT;
        m.start=10u+((uint32_t)h[6]<<21)+((uint32_t)h[7]<<14)+((uint32_t)h[8]<<7)+h[9];
        if(h[3]==4&&(h[5]&16u))m.start+=10;
    }
    if(m.start>=m.end)return WAV_FORMAT;
    uint64_t p=m.start;
    if(idx){idx->used=idx->count=0;idx->pos=m.start;}
    for(;p<m.end;){
        if(m.end-p<4)return WAV_FORMAT;
        const uint8_t *header=h;
        if(window){
            if(p<base||p-base>cached||cached-(unsigned)(p-base)<4u){
                base=p;cached=m.end-p<capacity?(unsigned)(m.end-p):capacity;
                if(stats)stats->reads++;
                if(!rd(ctx,p,window,cached))return WAV_IO;
            }
            header=window+(unsigned)(p-base);
        }else{
            if(stats)stats->reads++;
            if(!rd(ctx,p,h,4))return WAV_IO;
        }
        /* Only a frame boundary can start ID3v1. A blind tail probe can
         * mistake bytes inside the last MPEG frame for a trailer. */
        if(m.end-p==128u&&header[0]=='T'&&header[1]=='A'&&header[2]=='G'){m.end=p;break;}
        if(stats)stats->headers++;
        wav_result e=mp3_parse_header(header,&f);if(e)return e;
        if(f.bytes>m.end-p)return WAV_FORMAT;
        if(!m.count){m.rate=f.rate;m.channels=f.channels;
            if(window&&cached-(unsigned)(p-base)>=f.bytes)(void)mp3_parse_gapless_hint(header,f.bytes,&m.gapless);
            if(prefix&&window){unsigned side=4u+((header[1]&1u)?0u:2u)+(f.channels==1u?17u:32u);
                if(f.bytes>=side+12u&&cached-(unsigned)(p-base)>=side+12u){const uint8_t *x=header+side;
                    if(((x[0]=='X'&&x[1]=='i'&&x[2]=='n'&&x[3]=='g')||(x[0]=='I'&&x[1]=='n'&&x[2]=='f'&&x[3]=='o'))&&(x[7]&1u)){
                        uint32_t hint=((uint32_t)x[8]<<24)|((uint32_t)x[9]<<16)|((uint32_t)x[10]<<8)|x[11];
                        /* Xing convention excludes its own frame. Treat the
                         * count as a hint; verify physical EOF regardless. */
                        if(hint<(m.end-m.start)/96u)tag_count=hint+1u;
                    }
                }
            }
        }
        else if(m.rate!=f.rate||m.channels!=f.channels)return WAV_UNSUPPORTED;
        if(idx&&m.count%MYY_MP3_INDEX_STRIDE==0){if(idx->used>=MYY_MP3_INDEX_CAP)return WAV_RANGE;idx->offsets[idx->used++]=(uint32_t)p;}
        p+=f.bytes;m.count++;
        if(prefix&&m.count>=16u)break;
    }
    if(!m.count)return WAV_FORMAT;
    if(idx){idx->count=m.count;idx->pos=p;}
    if(prefix&&p<m.end){
        uint64_t estimate=(m.end-m.start)*m.count/(p-m.start);
        if(tag_count>m.count)estimate=tag_count;
        if(estimate<=m.count)estimate=m.count+1u;
        m.count=(unsigned)estimate;
    }
    m.pos=m.start;*s=m;
    *info=(wav_info){.offset=m.start,.bytes=(uint64_t)m.count*1152u*m.channels*3u,.frames=(uint64_t)m.count*1152u,.rate=m.rate,.channels=m.channels,.bits=24,.align=m.channels*3u};
    return WAV_OK;
}
wav_result mp3_scan_buffered(wav_read_at rd,void *ctx,uint64_t size,mp3_stream *s,wav_info *info,uint8_t *window,unsigned capacity,mp3_scan_stats *stats){
    return scan_impl(rd,ctx,size,s,info,window,capacity,stats,false,0);
}
wav_result mp3_scan_buffered_indexed(wav_read_at rd,void *ctx,uint64_t size,mp3_stream *s,wav_info *info,uint8_t *window,unsigned capacity,mp3_scan_stats *stats,mp3_index *idx){
    return scan_impl(rd,ctx,size,s,info,window,capacity,stats,false,idx);
}
wav_result mp3_open_prefix(wav_read_at rd,void *ctx,uint64_t size,mp3_stream *s,wav_info *info,uint8_t *window,unsigned capacity,mp3_scan_stats *stats){
    return scan_impl(rd,ctx,size,s,info,window,capacity,stats,true,0);
}
wav_result mp3_open_prefix_indexed(wav_read_at rd,void *ctx,uint64_t size,mp3_stream *s,wav_info *info,uint8_t *window,unsigned capacity,mp3_scan_stats *stats,mp3_index *idx){
    return scan_impl(rd,ctx,size,s,info,window,capacity,stats,true,idx);
}
wav_result mp3_index_step(mp3_stream *s,wav_read_at rd,void *ctx,mp3_index *idx,uint8_t *window,unsigned capacity,mp3_scan_stats *stats,bool *done){
    /* The live stream already has an ID3-stripped range. Scan from that
     * boundary, never read or decode arbitrary payload as a frame header. */
    if(!s||!rd||!idx||!window||!done||capacity<4||s->end<=s->start||s->end>MYY_MP3_MAX_SCAN_BYTES)return WAV_RANGE;
    *done=false;
    if(idx->pos<s->start||idx->pos>s->end||idx->used>MYY_MP3_INDEX_CAP)return WAV_RANGE;
    /* end and the verified starting position are bounded by 32 MiB.
     * Keep the scan cursor in RV32 registers; the public offsets stay 64-bit.
     * No guessed CBR/VBR position or unverified frame is accepted. */
    uint32_t base=0,end=(uint32_t)s->end,p=(uint32_t)idx->pos;
    unsigned cached=0;bool filled=false;
    if(stats)*stats=(mp3_scan_stats){0};
    while(p<end){
        if(end-p<4u)return WAV_FORMAT;
        if(p<base||p-base>cached||cached-(p-base)<4u){if(filled)return WAV_OK;filled=true;base=p;cached=end-p<capacity?end-p:capacity;if(stats)stats->reads++;if(!rd(ctx,p,window,cached))return WAV_IO;}
        const uint8_t *header=window+(p-base);
        if(end-p==128u&&header[0]=='T'&&header[1]=='A'&&header[2]=='G'){s->end=p;break;}
        mp3_header h;wav_result e=mp3_parse_header(header,&h);if(e)return e;
        if(h.rate!=s->rate||h.channels!=s->channels||h.bytes>end-p)return WAV_FORMAT;
        if(idx->count%MYY_MP3_INDEX_STRIDE==0){if(idx->used>=MYY_MP3_INDEX_CAP)return WAV_RANGE;idx->offsets[idx->used++]=p;}
        idx->count++;p+=h.bytes;idx->pos=p;if(stats)stats->headers++;
    }
    *done=true;s->count=idx->count;return idx->count?WAV_OK:WAV_FORMAT;
}
wav_result mp3_scan(wav_read_at rd,void *ctx,uint64_t size,mp3_stream *s,wav_info *info){
    return mp3_scan_buffered(rd,ctx,size,s,info,0,0,0);
}
wav_result mp3_read_frame(mp3_stream *s,wav_read_at rd,void *ctx,uint8_t *buf,mp3_header *h){
    if(!s||!rd||!buf||!h||s->pos>s->end||s->end-s->pos<4)return WAV_RANGE;
    if(!rd(ctx,s->pos,buf,4))return WAV_IO;
    wav_result e=mp3_parse_header(buf,h);if(e)return e;
    if(h->rate!=s->rate||h->channels!=s->channels||h->bytes>s->end-s->pos)return WAV_FORMAT;
    if(!rd(ctx,s->pos+4,buf+4,h->bytes-4))return WAV_IO;
    s->pos+=h->bytes;
    /* Fast-open path defers ID3v1 tail access until it is reached, avoiding
     * a full FAT chain walk at initial open. */
    if(s->end-s->pos==128u){uint8_t tag[3];if(!rd(ctx,s->pos,tag,3))return WAV_IO;if(tag[0]=='T'&&tag[1]=='A'&&tag[2]=='G')s->end=s->pos;}
    return WAV_OK;
}
static bool pack(float f,uint32_t *o){
    if(f!=f||f>3.402823466e38f||f< -3.402823466e38f)return false;
    int32_t q;
    if(f>=1.0f)q=8388607;
    else if(f<=-1.0f)q=-8388608;
    else {float v=f*8388608.0f;q=(int32_t)(v+(v>=0?0.5f:-0.5f));if(q>8388607)q=8388607;if(q< -8388608)q=-8388608;}
    *o=(uint32_t)q;return true;
}
#ifdef ESP_PLATFORM
#define mp3_pack24 mp3_pack24_impl
#endif
bool mp3_pack24(const float *in,unsigned n,unsigned ch,uint8_t *raw,uint32_t *slots){
    if(!in||!raw||!slots||!n||n>256||(ch!=1&&ch!=2))return false;
    for(unsigned i=0;i<n;i++){
        uint32_t l,r;if(!pack(*in++,&l))return false;
        r=l;if(ch==2&&!pack(*in++,&r))return false;
        *raw++=(uint8_t)l;*raw++=(uint8_t)(l>>8);*raw++=(uint8_t)(l>>16);
        if(ch==2){*raw++=(uint8_t)r;*raw++=(uint8_t)(r>>8);*raw++=(uint8_t)(r>>16);}
        *slots++=l<<8;*slots++=r<<8;
    }
    return true;
}
