#include "mp3_decoder.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define MYY_MP3_SCRATCH_ATTR EXT_RAM_BSS_ATTR
#else
#define MYY_MP3_SCRATCH_ATTR
#endif
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#define MINIMP3_FLOAT_OUTPUT
#define MINIMP3_IMPLEMENTATION
#include "minimp3_myy.h"
static mp3dec_t dec;
static MYY_MP3_SCRATCH_ATTR float samples[MINIMP3_MAX_SAMPLES_PER_FRAME];
#if MYY_MP3_NEXT_PRIME
typedef struct {
    mp3dec_t after;
    float pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    uint8_t bytes[MYY_MP3_MAX_FRAME_BYTES];
    mp3_header header;
} prime_slot;
/* Each slot holds the complete post-frame decoder state. On any mismatch,
 * the live decoder retains only the state of the last verified frame. */
static MYY_MP3_SCRATCH_ATTR prime_slot prime[MYY_MP3_PRIME_MAX];
static unsigned prime_count, prime_cursor;
static bool fresh, adopting;
static unsigned prime_hits;
void mp3_decoder_prime_clear(void){prime_count=prime_cursor=0;adopting=false;}
unsigned mp3_decoder_prime_count(void){return prime_count;}
unsigned mp3_decoder_prime_hits(void){return prime_hits;}
bool mp3_decoder_prime_snapshot(unsigned at,uint8_t *buf,mp3_header *h){
    if(at>=prime_count||adopting||!buf||!h)return false;
    const prime_slot *p=&prime[at];*h=p->header;
    memcpy(buf,p->bytes,h->bytes);return true;
}
const float *mp3_decoder_prime_peek_at(unsigned at,const uint8_t *buf,const mp3_header *h){
    if(at>=prime_count||adopting||!buf||!h)return 0;
    const prime_slot *p=&prime[at];
    return h->bytes==p->header.bytes&&h->rate==p->header.rate&&h->channels==p->header.channels&&
        h->samples==p->header.samples&&!memcmp(buf,p->bytes,h->bytes)?p->pcm:0;
}
const float *mp3_decoder_prime_peek(const uint8_t *buf,const mp3_header *h){return mp3_decoder_prime_peek_at(0,buf,h);}
#endif
#ifdef ESP_PLATFORM
#define mp3_decoder_reset mp3_decoder_reset_impl
#define mp3_decoder_frame mp3_decoder_frame_impl
#define mp3_decoder_prime mp3_decoder_prime_impl
#endif
void mp3_decoder_reset(void){mp3dec_init(&dec);
#if MYY_MP3_NEXT_PRIME
    fresh=true;adopting=false;prime_cursor=0;
#endif
}
static wav_result decode(mp3dec_t *state,float *pcm,const uint8_t *buf,const mp3_header *h,const float **out){
    if(!buf||!h||h->bytes>MYY_MP3_MAX_FRAME_BYTES||h->bytes<6)return WAV_RANGE;
    unsigned side=(buf[1]&1u)?4u:6u;
    if(h->bytes<side+2u)return WAV_FORMAT;
    unsigned need=((unsigned)buf[side]<<1)|(buf[side+1]>>7);
    bool missing=need>(state->header[0]==255?(unsigned)state->reserv:0u);
    mp3dec_frame_info_t i={0};
    int n=mp3dec_decode_frame(state,buf,(int)h->bytes,pcm,&i);
    if(i.frame_offset!=0||i.frame_bytes!=(int)h->bytes||i.layer!=3||i.hz!=(int)h->rate||i.channels!=(int)h->channels)return WAV_FORMAT;
    if(n!=(int)h->samples){if(!out&&n==0&&missing&&state->header[0]==255)return WAV_OK;return WAV_FORMAT;}
    if(out)*out=pcm;
    return WAV_OK;
}

#if MYY_MP3_NEXT_PRIME
bool mp3_decoder_prime(const uint8_t *buf,const mp3_header *h){
    if(adopting||prime_count>=MYY_MP3_PRIME_MAX)return false;
    const float *out=0;mp3_header parsed;
    if(!buf||!h||h->bytes<4u||mp3_parse_header(buf,&parsed)!=WAV_OK||
       parsed.bytes!=h->bytes||parsed.rate!=h->rate||parsed.channels!=h->channels||parsed.samples!=h->samples)return false;
    prime_slot *p=&prime[prime_count];
    if(prime_count){
        const prime_slot *prev=&prime[prime_count-1u];
        if(h->rate!=prev->header.rate||h->channels!=prev->header.channels)return false;
        memcpy(&p->after,&prev->after,sizeof p->after);
    }else mp3dec_init(&p->after);
    if(decode(&p->after,p->pcm,buf,h,&out)!=WAV_OK)return false;
    memcpy(p->bytes,buf,h->bytes);p->header=*h;prime_count++;return true;
}
#endif
wav_result mp3_decoder_frame(const uint8_t *buf,const mp3_header *h,const float **out){
#if MYY_MP3_NEXT_PRIME
    bool first=fresh;fresh=false;
    if(first&&prime_count){adopting=true;prime_cursor=0;}
    if(adopting){
        const prime_slot *p=&prime[prime_cursor];
        if(out&&buf&&h&&h->bytes==p->header.bytes&&h->rate==p->header.rate&&
           h->channels==p->header.channels&&h->samples==p->header.samples&&
           !memcmp(buf,p->bytes,h->bytes)){
            memcpy(&dec,&p->after,sizeof dec);
            memcpy(samples,p->pcm,h->samples*h->channels*sizeof(float));
            *out=samples;prime_hits++;
            if(++prime_cursor==prime_count)mp3_decoder_prime_clear();
            return WAV_OK;
        }
        mp3_decoder_prime_clear();
    }
#endif
    return decode(&dec,samples,buf,h,out);
}
