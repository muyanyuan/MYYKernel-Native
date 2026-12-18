/* Mock storage and DMA, but compile the actual production pcm_fill/cross_join.
 * No S31 registers or real DAC are touched. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "source_control.h"
#include "wav_successor.h"
#define MYY_WAV_PLAYER 1
#define MYY_WAV_CONTINUOUS 1
#define FENCE() ((void)0)
static st_service service;
static uint8_t files[2][45+20000*6];
static unsigned lens[2],live[4],file_id[4],pos[4],cache_calls,reads;
static bool miss,fail_open,fail_seek;
static void put16(uint8_t *p,unsigned n){p[0]=n;p[1]=n>>8;}
static void put32(uint8_t *p,unsigned n){put16(p,n);put16(p+2,n>>16);}
static void makewav(unsigned id,unsigned count,unsigned rate,unsigned channels,unsigned bits){
    uint8_t *p=files[id];unsigned align=channels*(bits/8),bytes=count*align;
    memcpy(p,"RIFF",4);put32(p+4,36+bytes+(bytes&1u));memcpy(p+8,"WAVEfmt ",8);put32(p+16,16);
    put16(p+20,1);put16(p+22,channels);put32(p+24,rate);put32(p+28,rate*align);put16(p+32,align);put16(p+34,bits);
    memcpy(p+36,"data",4);put32(p+40,bytes);lens[id]=44+bytes+(bytes&1u);if(bytes&1u)p[44+bytes]=0;
    for(unsigned i=0;i<bytes;i++)p[44+i]=(uint8_t)(i*37+id*83+17);
}
static fs_entry entry(unsigned i){fs_entry e={.first=i+2,.size=lens[i],.valid=lens[i],.contiguous=true};strcpy(e.name,"test.wav");return e;}
unsigned myy_source_format(const char *n){return strstr(n,".wav")?1u:0u;}
fs_result st_open(st_service *s,const fs_entry *e,uint32_t *h){
    if(s!=&service||fail_open||!s->online||e->first<2||e->first>3)return FS_IO;
    for(unsigned j=0;j<4;j++)if(!live[j]){live[j]=1;file_id[j]=e->first-2;pos[j]=0;*h=j;return FS_OK;}return FS_RANGE;
}
fs_result st_close(st_service *s,uint32_t h){if(s!=&service||h>=4||!live[h])return FS_RANGE;live[h]=0;return FS_OK;}
fs_result st_seek(st_service *s,uint32_t h,uint64_t off){if(s!=&service||h>=4||!live[h]||off>lens[file_id[h]]||fail_seek)return FS_RANGE;pos[h]=off;return FS_OK;}
bool st_read_cached_at(st_service *s,uint32_t h,uint64_t off,uint8_t *out,unsigned n){
    cache_calls++;if(miss||s!=&service||h>=4||!live[h]||off>lens[file_id[h]]||n>lens[file_id[h]]-off)return false;
    memcpy(out,files[file_id[h]]+off,n);return true;
}
fs_result st_read(st_service *s,uint32_t h,uint8_t *out,unsigned n,unsigned *got){
    reads++;if(s!=&service||h>=4||!live[h]||n>lens[file_id[h]]-pos[h])return FS_IO;
    memcpy(out,files[file_id[h]]+pos[h],n);pos[h]+=n;*got=n;return FS_OK;
}
void myy_wav_close(myy_wav_source *s){if(s->live){assert(!st_close(s->service,s->handle));s->live=false;}}
wav_result myy_wav_read_limit(myy_wav_source *s,uint8_t *raw,uint32_t *out,unsigned *n,unsigned limit){
    assert(s->live&&!s->mp3&&!s->flac&&limit<=256&&limit<=s->info.frames-s->frames);
    unsigned got=0;if(st_read(s->service,s->handle,raw,limit*s->info.align,&got)||got!=limit*s->info.align)return WAV_IO;
    if(!wav_unpack(&s->info,raw,limit,out))return WAV_FORMAT;
    s->frames+=limit;*n=limit;return WAV_OK;
}
static volatile uint32_t stream_buf[MYY_PCM_POOL][MYY_STREAM_WORDS],pcm_ready,pcm_tag[MYY_PCM_POOL];
static uint32_t pcm_crc[MYY_PCM_POOL],crc_table[256];
static myy_wav_source wav_src;
static uint8_t wav_raw[MYY_I2S_FRAMES*6u];
static uint32_t wav_words[MYY_STREAM_WORDS],wav_data_crc,wav_slot_crc,wav_end_block;
static bool wav_mode,wav_prefix,wav_analog,wav_eof,source_tail_rejected;
static unsigned irq_fault,wav_error;
static myy_source_control source_ctl;
static uint32_t source_generation;
static uint64_t source_offset;
static struct {uint32_t completed;} stream_ring;
static bool source_seek_pending;
#define esp_rom_printf(...) ((void)0)
#include "cross_production.inc"
static unsigned open_count(void){unsigned n=0;for(unsigned i=0;i<4;i++)n+=live[i];return n;}
static void reset_case(unsigned a,unsigned b,unsigned rate,unsigned channels,unsigned bits,unsigned offset){
    memset(live,0,sizeof live);service.online=true;service.fault=false;miss=fail_open=fail_seek=false;reads=cache_calls=0;
    makewav(0,a,rate,channels,bits);makewav(1,b,rate,channels,bits);fs_entry e=entry(0);
    wav_src=(myy_wav_source){.service=&service,.info={44,(uint64_t)a*channels*(bits/8),a,rate,channels,bits,channels*(bits/8)},.frames=offset,.live=true};
    assert(!st_open(&service,&e,&wav_src.handle));assert(!st_seek(&service,wav_src.handle,44+offset*wav_src.info.align));
    wav_mode=wav_analog=true;wav_prefix=wav_eof=source_tail_rejected=false;wav_error=irq_fault=0;source_offset=offset;source_generation=UINT32_MAX;
    wav_data_crc=wav_slot_crc=~0u;wav_end_block=pcm_ready=stream_ring.completed=0;source_seek_pending=false;myy_pcm_crc_init(crc_table);myy_source_init(&source_ctl);assert(myy_source_seed_track(&source_ctl,source_generation));cross_reset();
}
static void prepare(void){fs_entry e=entry(1);unsigned before=reads;assert(myy_wav_successor_prepare(&cross_next,&service,&e,19,wav_src.info));assert(reads==before&&open_count()==1);assert(myy_wav_successor_matches(&cross_next,&service,&e,19));}
static void run_pair(unsigned split,unsigned channels,unsigned bits,unsigned rate,unsigned offset){
    unsigned a=256+split+offset,b=600,blocks=(256+split+b+255)/256;
    reset_case(a,b,rate,channels,bits,offset);prepare();
    uint32_t want[2][2*1024];wav_info spec=wav_src.info;
    /* Real wav_unpack supports only <=256 frames per call. */
    for(unsigned id=0;id<2;id++)for(unsigned f=0,n=id?b:a;f<n;f+=256){unsigned take=n-f>256?256:n-f;assert(wav_unpack(&spec,files[id]+44+f*spec.align,take,want[id]+2*f));}
    bool event=false;
    for(unsigned blk=0;blk<blocks;blk++){
        assert(pcm_fill(blk));assert(pcm_tag[blk]==blk);assert(myy_pcm_crc_block(crc_table,stream_buf[blk])==pcm_crc[blk]);
        for(unsigned i=0;i<MYY_STREAM_WORDS;i++){
            unsigned word=blk*MYY_STREAM_WORDS+i,first_words=(a-offset)*2;
            uint32_t expected=word<first_words?want[0][word+offset*2]:word<first_words+b*2?want[1][word-first_words]:0;
            assert(stream_buf[blk][i]==expected);
        }
        uint64_t total;myy_track_cursor t;
        assert(myy_source_dma_snapshot(&source_ctl,blk+1,&total,&t));unsigned played=(blk+1)*256;
        if(played>a-offset){unsigned n=played-(a-offset);if(n>b)n=b;assert(t.generation==1&&t.frames==n);}
        else assert(t.generation==UINT32_MAX&&t.frames==played);
        stream_ring.completed=blk+1;unsigned index=99;
        if(played>a-offset){
            if(!event){assert(cross_notice&&source_position()==a&&source_duration_frames()==a);assert(myy_s31_source_cross_take(&index)&&index==19);event=true;}
            else assert(!myy_s31_source_cross_take(&index));
            assert(source_position()==t.frames&&source_duration_frames()==b);
        }else {assert(!myy_s31_source_cross_take(&index));assert(source_position()==offset+played&&source_duration_frames()==a);}
        assert(myy_source_retire(&source_ctl,blk));assert(check_account(4)==4);
    }
    assert(check_account(2)==2);assert(event&&cross_used&&!cross_notice&&cross_index==19&&cross_previous_frames==a-offset&&cross_previous_duration==a&&cross_previous_offset==offset);
    assert(wav_eof&&wav_end_block==blocks&&wav_src.frames==b&&source_ctl.produced==a-offset+b&&source_ctl.retired==source_ctl.produced);
    assert(open_count()==1);myy_wav_close(&wav_src);assert(!open_count());
}
/* A real 32-block producer lead, with repeated A/B tracks and DMA/CRC
 * retirement lag. The source may be one track ahead of the visible UI. */
static uint32_t chain_pcm[2][2*20000];
static void chain_prepare(unsigned id){fs_entry e=entry(id);unsigned before=reads;assert(myy_wav_successor_prepare(&cross_next,&service,&e,id,wav_src.info));assert(reads==before&&open_count()==1);}
static void run_chain(unsigned split,unsigned channels,unsigned bits,unsigned rate){
    const unsigned len[2]={16384u+split,16639u-split};
    const unsigned offset=split%13u,tracks=5u;
    unsigned ends[5],total=0;
    reset_case(len[0],len[1],rate,channels,bits,offset);chain_prepare(1);
    wav_info spec=wav_src.info;
    for(unsigned id=0;id<2;id++)for(unsigned f=0;f<len[id];f+=256u){unsigned n=len[id]-f;if(n>256u)n=256u;assert(wav_unpack(&spec,files[id]+44+f*spec.align,n,chain_pcm[id]+2*f));}
    for(unsigned j=0;j<tracks;j++){total+=len[j%2u]-(j?0u:offset);ends[j]=total;}
    unsigned blocks=(total+255u)/256u,visible=0,next_block=0;
    bool second_pending=false;
    for(;next_block<MYY_PCM_POOL;next_block++)assert(pcm_fill(next_block));
    for(unsigned blk=0;blk<blocks;blk++){
        unsigned slot=MYY_PCM_INDEX(blk);assert(pcm_tag[slot]==blk&&pcm_crc[slot]==myy_pcm_crc_block(crc_table,stream_buf[slot]));
        for(unsigned f=0;f<256u;f++){
            unsigned abs=blk*256u+f,j=0;while(j<tracks&&abs>=ends[j])j++;
            unsigned pos=j?abs-ends[j-1]:abs+offset;
            for(unsigned ch=0;ch<2;ch++)assert(stream_buf[slot][2*f+ch]==(j<tracks?chain_pcm[j%2u][2*pos+ch]:0u));
        }
        stream_ring.completed=blk+1u;unsigned ix=99;uint64_t played;myy_track_cursor t;
        assert(myy_source_dma_snapshot(&source_ctl,blk+1u,&played,&t));
        unsigned j=0;while(j+1u<tracks&&played>ends[j])j++;
        assert(t.generation==(j?j:UINT32_MAX)&&t.frames==played-(j?ends[j-1u]:0u));
        bool event=myy_s31_source_cross_take(&ix);
        assert(event==(j!=visible));
        if(event){assert(ix==j%2u&&j==visible+1u&&!cross_can_join());visible=j;}
        if(cross_boundaries>=2u&&cross_notice){assert(!cross_can_join());second_pending=true;}
        assert(myy_source_retire(&source_ctl,blk));assert(check_account(4)==4);
        if(event){assert(cross_can_join());if(j+1u<tracks)chain_prepare((j+1u)%2u);}
        if(next_block<blocks){assert(pcm_fill(next_block));next_block++;}
    }
    assert(second_pending&&visible==tracks-1u&&cross_boundaries==tracks-1u&&!cross_notice);
    assert(check_account(2)==2&&source_ctl.produced==total&&source_ctl.retired==total&&open_count()==1);
    myy_wav_close(&wav_src);assert(!open_count());
}
int main(void){
    unsigned cases=0;
    for(unsigned r=0;r<3;r++)for(unsigned ch=1;ch<=2;ch++)for(unsigned b=16;b<=24;b+=8)for(unsigned split=0;split<256;split++){
        run_pair(split,ch,b,r==0?32000:r==1?44100:48000,split%13);cases++;
    }
    reset_case(300,600,44100,2,24,0);prepare();assert(pcm_fill(0)&&pcm_fill(1)&&cross_used&&cross_notice);
    assert(myy_source_retire(&source_ctl,0));stream_ring.completed=1;assert(check_account(4)==4&&source_position()==256&&source_duration_frames()==300);
    assert(check_account(2)==3);myy_wav_close(&wav_src);
    reset_case(300,600,44100,2,24,0);fs_entry e=entry(1);miss=true;assert(!myy_wav_successor_prepare(&cross_next,&service,&e,19,wav_src.info)&&open_count()==1&&!reads);miss=false;
    wav_info wrong=wav_src.info;wrong.rate=48000;assert(!myy_wav_successor_prepare(&cross_next,&service,&e,19,wrong)&&open_count()==1);
    e.valid--;assert(!myy_wav_successor_prepare(&cross_next,&service,&e,19,wav_src.info));prepare();
    /* Mismatched candidate and storage failure cannot advance generation. */
    fail_seek=true;assert(pcm_fill(0));assert(pcm_fill(1));assert(!cross_used&&wav_eof&&source_generation==UINT32_MAX&&source_ctl.produced==300&&open_count()==1);
    fail_seek=false;assert(pcm_fill(2));assert(source_ctl.produced==300&&!cross_used);myy_wav_close(&wav_src);
    reset_case(300,600,44100,2,24,0);prepare();assert(pcm_fill(0));cross_next.ready=false;assert(pcm_fill(1));assert(wav_eof&&!cross_used);prepare();assert(pcm_fill(2));assert(!cross_used&&source_ctl.produced==300);myy_wav_close(&wav_src);
    reset_case(256,600,44100,2,24,0);prepare();assert(pcm_fill(0));source_ctl.paused=true;source_ctl.hold=true;assert(pcm_fill(1));assert(!cross_used&&source_ctl.produced==256);myy_wav_close(&wav_src);
    reset_case(256,128,44100,2,24,0);e=entry(1);assert(!myy_wav_successor_prepare(&cross_next,&service,&e,19,wav_src.info)&&open_count()==1);myy_wav_close(&wav_src);
    unsigned chains=0;
    for(unsigned r=0;r<3;r++)for(unsigned c=1;c<=2;c++)for(unsigned b=16;b<=24;b+=8)for(unsigned split=0;split<256;split+=17){run_chain(split,c,b,r==0?32000:r==1?44100:48000);chains++;}
    printf("PASS %u five-track WAV chains with 32-block producer lead, four real boundary transitions, full PCM/CRC, wrapped generations, pending-boundary lock, cancellation accounting\n",chains);
    printf("PASS %u production pcm_fill WAV pairs (all 256 boundaries, 3 rates, mono/stereo, 16/24 bit, seek offsets), exact packed samples, CRC, generations, DMA/UI boundary, retirement/accounting and handle balance; cache miss/spec/seek failure/late/paused/short fallback\n",cases);
}
