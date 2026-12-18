#define main fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
static uint8_t wave[20000];
static unsigned length;
static unsigned make_wave(unsigned rate,unsigned bits,unsigned ch,unsigned frames,bool extensible){
    memset(wave,0,sizeof(wave));memcpy(wave,"RIFF",4);memcpy(wave+8,"WAVEJUNK",8);w32(wave+16,3);wave[20]=1;wave[21]=2;wave[22]=3;
    unsigned f=24;memcpy(wave+f,"fmt ",4);w32(wave+f+4,extensible?40:16);uint8_t *p=wave+f+8;
    w16(p,extensible?0xfffe:1);w16(p+2,ch);w32(p+4,rate);unsigned align=ch*(bits/8);w32(p+8,rate*align);w16(p+12,align);w16(p+14,bits);
    if(extensible){w16(p+16,22);w16(p+18,bits);w32(p+20,ch==2?3:4);const uint8_t guid[]={1,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};memcpy(p+24,guid,16);}
    unsigned d0=f+8+(extensible?40:16);memcpy(wave+d0,"data",4);unsigned n=frames*align;w32(wave+d0+4,n);unsigned start=d0+8;
    for(unsigned i=0;i<n;i++)wave[start+i]=(uint8_t)(i*41u+129u);
    length=start+n+(n&1u);w32(wave+4,length-8);return start;
}
static bool rdmem(void *ctx,uint64_t off,uint8_t *p,unsigned n){(void)ctx;if(off>length||n>length-off)return false;memcpy(p,wave+off,n);return true;}
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static uint8_t cache[ST_LINES*ST_LINE_BYTES],raw_pcm[2048];static uint32_t slots[512];
static void media(unsigned n){reset();exboot(0);w32(at(24)+8,0xffffffff);const uint16_t marker[]={'M','Y','Y','P','L','A','Y','.','W','A','V'};exset(at(600),marker,11,3,n,n,3,false);for(unsigned i=0;i<n;i+=512)memcpy(at(601+i/512),wave+i,n-i<512?n-i:512);}
#ifndef MYY_WAV_TEST_MAIN
#define MYY_WAV_TEST_MAIN main
#endif
int MYY_WAV_TEST_MAIN(void){
    static const unsigned rates[]={32000,44100,48000,88200,96000,176400,192000,352800,384000};
    for(unsigned i=0;i<sizeof rates/sizeof rates[0];i++)for(unsigned b=16;b<=32;b+=8)for(unsigned ch=1;ch<=2;ch++)for(unsigned ext=0;ext<=1;ext++){
        unsigned start=make_wave(rates[i],b,ch,513,ext!=0);wav_info w;
        assert(wav_parse(rdmem,0,length,&w)==WAV_OK&&w.rate==rates[i]&&w.bits==b&&w.channels==ch&&w.offset==start&&w.frames==513);
        assert(wav_unpack(&w,wave+start,256,slots));for(unsigned j=0;j<256;j++)for(unsigned k=0;k<2;k++){
            uint8_t *p=wave+start+(j*ch+(ch==1?0:k))*(b/8);uint32_t a=0;for(unsigned z=0;z<b/8;z++)a|=(uint32_t)p[z]<<(8*z);assert(slots[2*j+k]==a<<(32-b));}
    }
    wav_info w;make_wave(192000,24,2,513,true);assert(wav_parse(rdmem,0,length-1,&w)==WAV_FORMAT);w16(wave+24+8+18,20);assert(wav_parse(rdmem,0,length,&w)==WAV_UNSUPPORTED);
    make_wave(48000,16,2,513,false);w16(wave+32,3);assert(wav_parse(rdmem,0,length,&w)==WAV_UNSUPPORTED);make_wave(48000,16,2,513,false);w16(wave+44,3);assert(wav_parse(rdmem,0,length,&w)==WAV_FORMAT);
    unsigned start=make_wave(384000,24,2,2049,true);media(length);st_service st={0};myy_wav_source src={0};assert(st_mount(&st,0,capacity,blocks,cache,32)==FS_OK);assert(myy_wav_open(&src,&st)==WAV_OK);unsigned total=0,n;uint32_t crc=~0u;while(total<2049){assert(myy_wav_read(&src,raw_pcm,slots,&n)==WAV_OK&&n>0);assert(!memcmp(raw_pcm,wave+start+total*6,n*6));crc=sd_crc32_update(crc,raw_pcm,n*6);total+=n;}assert(total==2049&&~crc==sd_crc32(wave+start,2049*6));assert(myy_wav_read(&src,raw_pcm,slots,&n)==WAV_OK&&n==0);myy_wav_close(&src);assert(!src.live);
    assert(!myy_wav_open(&src,&st));assert(myy_wav_seek_pcm(&src,2049)==WAV_RANGE);assert(!myy_wav_seek_pcm(&src,777));
    assert(!myy_wav_read_limit(&src,raw_pcm,slots,&n,19)&&n==19&&src.frames==796&&!memcmp(raw_pcm,wave+start+777*6,19*6));
    assert(!myy_wav_seek_pcm(&src,2048));assert(!myy_wav_read(&src,raw_pcm,slots,&n)&&n==1&&!memcmp(raw_pcm,wave+start+2048*6,6));myy_wav_close(&src);
    puts("PASS WAV exact seek, partial read, last sample, reject EOF offset");
    media(length);assert(!st_mount(&st,0,capacity,blocks,cache,4));assert(!myy_wav_open(&src,&st));fail_lba=604;assert(myy_wav_read(&src,raw_pcm,slots,&n)==WAV_IO&&n==0&&!st.online);myy_wav_close(&src);
    puts("PASS WAV RIFF/PCM/extensible 108 format combinations, odd chunk padding, signed sample slots, EOF/short I/O, actual exFAT resident stream and CRC");return 0;
}
