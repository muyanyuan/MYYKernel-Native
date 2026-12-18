#include "mp3_stream.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t file[4*1024*1024],window[MYY_MP3_SCAN_WINDOW];
static unsigned length,reads;static uint64_t fail_offset=UINT64_MAX;
static bool rd(void *ctx,uint64_t off,uint8_t *p,unsigned n){(void)ctx;reads++;if(off>length||n>length-off||(fail_offset>=off&&fail_offset-off<n))return false;memcpy(p,file+off,n);return true;}
static void make_file(unsigned count,bool tag){
    memset(file,0,sizeof file);unsigned p=0;
    if(tag){memcpy(file,"ID3\x04\x00\x00\x00\x00\x00\x23",10);p=45;}
    for(unsigned i=0;i<count;i++){
        uint8_t h[]={0xff,0xfb,(uint8_t)(((1u+i%14u)<<4)|((i&1u)<<1)),0};mp3_header info;
        assert(mp3_parse_header(h,&info)==WAV_OK);assert(p+info.bytes+128<sizeof file);memcpy(file+p,h,4);p+=info.bytes;
    }
    if(tag){memcpy(file+p,"TAG",3);p+=128;}length=p;
}
static wav_result scan(unsigned cap,mp3_stream *s,wav_info *w,mp3_scan_stats *stats){reads=0;wav_result e=mp3_scan_buffered(rd,0,length,s,w,window,cap,stats);assert(stats->reads==reads);return e;}
static void equal(mp3_stream a,mp3_stream b,wav_info x,wav_info y){assert(a.start==b.start&&a.end==b.end&&a.pos==b.pos&&a.rate==b.rate&&a.channels==b.channels&&a.count==b.count);assert(x.offset==y.offset&&x.bytes==y.bytes&&x.frames==y.frames&&x.rate==y.rate&&x.bits==y.bits&&x.channels==y.channels&&x.align==y.align);}
int main(void){mp3_stream a,b;wav_info x,y;mp3_scan_stats old,new;
    /* The last frame is larger than 128 bytes. TAG is inside its payload. */
    make_file(14,false);
    memcpy(file+length-128,"TAG",3);
    assert(scan(0,&a,&x,&old)==WAV_OK&&a.end==length&&a.count==14);
    assert(scan(16384,&b,&y,&new)==WAV_OK);
    equal(a,b,x,y);
    assert(!mp3_open_prefix(rd,0,length,&b,&y,window,sizeof window,&new));
    equal(a,b,x,y);
    memcpy(file+length,"TAG",3);length+=128;
    assert(scan(4,&b,&y,&new)==WAV_OK);
    equal(a,b,x,y);
    length--;
    assert(scan(16384,&b,&y,&new)==WAV_FORMAT);
    puts("PASS embedded TAG retained, genuine ID3v1 stripped, truncated trailer rejected");
    for(unsigned tag=0;tag<2;tag++){
        make_file(4096,tag);assert(scan(0,&a,&x,&old)==WAV_OK);assert(old.headers==4096&&old.reads==4097+tag);
        unsigned caps[]={1,4,5,17,511,512,513,1441,16384};
        for(unsigned j=0;j<sizeof caps/sizeof caps[0];j++){assert(scan(caps[j],&b,&y,&new)==WAV_OK);equal(a,b,x,y);assert(new.headers==old.headers);}
        assert(new.reads<old.reads/10);printf("PASS full VBR preflight tag=%u size=%u headers=%u reads=%u -> %u\n",tag,length,old.headers,old.reads,new.reads);
        file[a.start]=0;assert(scan(0,&a,&x,&old)==WAV_FORMAT);assert(scan(16384,&b,&y,&new)==WAV_FORMAT);
    }
    make_file(100,false);assert(scan(16384,&a,&x,&new)==WAV_OK);uint64_t p=a.start;
    for(unsigned i=0;i<90;i++){mp3_header h;assert(mp3_parse_header(file+p,&h)==WAV_OK);p+=h.bytes;}
    file[p]=0;assert(scan(16384,&b,&y,&new)==WAV_FORMAT);file[p]=255;
    length--;assert(scan(16384,&b,&y,&new)==WAV_FORMAT);length++;
    fail_offset=p;assert(scan(16384,&b,&y,&new)==WAV_IO);fail_offset=UINT64_MAX;
    assert(scan(16384,&b,&y,&new)==WAV_OK);assert(b.count==100);
    puts("PASS late corruption, truncation, I/O error, fresh reopen, boundary windows and exact count");
    static mp3_index idx;bool done=false;make_file(4096,true);
    reads=0;assert(!mp3_open_prefix(rd,0,length,&a,&x,window,sizeof window,&new));assert(new.headers==16&&new.reads==2&&reads==2);
    idx=(mp3_index){.pos=a.start};unsigned polls=0;
    do{assert(!mp3_index_step(&a,rd,0,&idx,window,sizeof window,&new,&done)&&new.reads<=1);polls++;assert(polls<1000);}while(!done);
    assert(a.count==4096&&idx.used==128&&idx.pos==a.end);
    make_file(100,false);assert(!mp3_open_prefix(rd,0,length,&a,&x,window,sizeof window,&new));p=a.start;
    for(unsigned i=0;i<90;i++){mp3_header h;assert(!mp3_parse_header(file+p,&h));p+=h.bytes;}
    file[p]=0;idx=(mp3_index){.pos=a.start};done=false;wav_result bad;
    do{bad=mp3_index_step(&a,rd,0,&idx,window,sizeof window,&new,&done);}while(!bad&&!done);
    assert(bad==WAV_FORMAT);printf("PASS prefix-only open, deferred ID3v1, 4096-frame index in %u bounded polls, late corruption rejected by index\n",polls);
}
