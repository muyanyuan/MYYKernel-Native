#define N 2048
#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "wav_source.h"
#include "mp3_stream.h"
static uint8_t encoded[160000],cache[ST_LINES*ST_LINE_BYTES],raw[1536];
static uint32_t slots[512];
static bool blocks(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+512*i))return false;return true;}
static unsigned read_file(const char *path,uint8_t *p,unsigned cap){FILE *f=fopen(path,"rb");assert(f);unsigned n=(unsigned)fread(p,1,cap,f);assert(feof(f)&&!ferror(f));fclose(f);return n;}
static void media(unsigned n){reset();exboot(0);w32(at(24)+8,0xffffffff);const uint16_t marker[]={'M','Y','Y','P','L','A','Y','.','M','P','3'};exset(at(600),marker,11,3,n,n,3,false);for(unsigned i=0;i<n;i+=512)memcpy(at(601+i/512),encoded+i,n-i<512?n-i:512);for(unsigned i=0;i<n;i+=512)memcpy(at(1598+i/512),encoded+i,n-i<512?n-i:512);}
static uint8_t full_pcm[5000000];
static void suffix_check(myy_wav_source *s,uint64_t target,unsigned total){
    unsigned steps=0,got;
    while(s->frames<target){assert(!myy_wav_discard_frame(s,target,raw));steps++;}
    assert(steps<=64u);
    uint64_t before=s->frames;
    while(before< s->info.frames){
        assert(!myy_wav_read(s,raw,slots,&got)&&got);
        assert(before*s->info.align+got*s->info.align<=total);
        assert(!memcmp(raw,full_pcm+before*s->info.align,got*s->info.align));
        before=s->frames;
    }
    assert(before*s->info.align==total);
    printf("PASS indexed seek target=%u preroll_steps=%u exact suffix\n",(unsigned)target,steps);
}
int main(int argc,char **argv){assert(argc==3);unsigned bytes=read_file(argv[1],encoded,sizeof encoded),n=read_file(argv[2],full_pcm,sizeof full_pcm);
    media(bytes);st_service st={0};myy_wav_source s={0};assert(!st_mount(&st,0,capacity,blocks,cache,32));
    assert(!myy_wav_open(&s,&st)&&s.mp3_fast&&s.mp3_scan_headers==16);
    unsigned estimated=(unsigned)s.info.frames,got;uint64_t before=0;
    do{assert(!myy_wav_read(&s,raw,slots,&got));assert(before*s.info.align+got*s.info.align<=n);assert(!memcmp(raw,full_pcm+before*s.info.align,got*s.info.align));before=s.frames;}while(got);
    assert(before*s.info.align==n&&!s.mp3_estimated);
    printf("PASS prefix startup headers=%u reads=%u initial_frames=%u actual_frames=%u\n",s.mp3_scan_headers,s.mp3_scan_reads,estimated,(unsigned)s.info.frames);
    myy_wav_close(&s);assert(!myy_wav_open(&s,&st));
    assert(s.mp3_index_reused&&s.mp3_indexed&&!s.mp3_estimated&&!s.mp3_index_reads);
    puts("PASS sequential EOF index saved without background scan");
    myy_wav_close(&s);assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(!myy_wav_open(&s,&st));
    /* Initial prefix target needs no full-file header scan. The target uses
     * the displayed duration; verify exact PCM at that sample offset. */
    uint64_t early=0,displayed=s.info.frames;unsigned commands=st.commands;
    assert(!myy_wav_seek_index(&s,20,&early)&&early==displayed*20/1000u&&!s.mp3_indexing&&!s.mp3_indexed&&!s.mp3_index_reads&&commands==st.commands);
    suffix_check(&s,early,n);
    myy_wav_close(&s);assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(!myy_wav_open(&s,&st));
    while(s.frames<32u*1152u)assert(!myy_wav_read(&s,raw,slots,&got)&&got);
    displayed=s.info.frames;commands=st.commands;
    assert(!myy_wav_seek_index(&s,40,&early)&&early==displayed*40/1000u&&!s.mp3_indexing&&!s.mp3_index_reads&&commands==st.commands);
    assert(s.frames<=early);suffix_check(&s,early,n);
    myy_wav_close(&s);assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(!myy_wav_open(&s,&st));
    unsigned slot=s.handle&3u;fs_file file_before=st.slot[slot].file;fs_volume vol_before=st.volume;
    unsigned misses=st.misses,hits=st.hits;commands=st.commands;
    /* Force a resident span sufficient for a sector-sized header scan but
     * not 4 KiB, preserving the live file and all physical data. */
    uint64_t next=s.info.offset;
    for(unsigned i=0;i<16u;i++){mp3_header h;assert(!mp3_parse_header(encoded+next,&h));next+=h.bytes;}
    assert(file_before.contiguous);
    uint64_t end_lba=st.volume.heap+(uint64_t)(file_before.first-2u)*st.volume.spc+next/512u+2u;
    st_line short_saved[ST_LINES];memcpy(short_saved,st.line,sizeof short_saved);
    for(unsigned i=0;i<ST_LINES;i++)if(st.line[i].valid){
        if(st.line[i].base>=end_lba)st.line[i].valid=false;
        else if(st.line[i].base+st.line[i].count>end_lba)st.line[i].count=(unsigned)(end_lba-st.line[i].base);
    }
    uint8_t probe[4096];assert(!st_read_cached_at(&st,s.handle,next,probe,sizeof probe));
    assert(st_read_cached_at(&st,s.handle,next,probe,512u));
    (void)myy_wav_index_cached(&s);
    assert(s.mp3_cache_headers>0&&st.commands==commands);
    memcpy(st.line,short_saved,sizeof short_saved);
    puts("PASS short resident MP3 header scan fallback, no backend reads");
    assert(st.commands==commands&&st.misses==misses&&st.hits==hits&&!memcmp(&file_before,&st.slot[slot].file,sizeof file_before)&&!memcmp(&vol_before,&st.volume,sizeof vol_before)&&st.online&&!st.fault);
    assert(s.mp3_cache_headers>0);
    /* A successful scan permits another bounded offer at the same MPEG
     * cursor. No playback or demand I/O occurs between these offers. */
    unsigned advanced=s.mp3_cache_headers;uint64_t cursor=s.frames;
    (void)myy_wav_index_cached(&s);
    assert(s.mp3_cache_headers>advanced&&s.frames==cursor&&st.commands==commands);
    puts("PASS repeated resident MP3 index advance without playback movement");
    /* Inject an absent cache window; cannot invoke backend or offline media. */
    st_line old_lines[ST_LINES];memcpy(old_lines,st.line,sizeof old_lines);for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    st.volume.cache_ok=false;assert(!st_read_cached_at(&st,s.handle,0,raw,512)&&st.commands==commands&&st.online&&!st.fault);
    /* Advance any remaining private-window headers until a true miss. A
     * repeated offer at unchanged cursor/generation must remain suppressed;
     * a published new generation must permit exactly another cache-only offer. */
    for(unsigned i=0;i<4096u&&s.mp3_cache_at==UINT64_MAX&&!s.mp3_indexed;i++)(void)myy_wav_index_cached(&s);
    assert(!s.mp3_indexed&&s.mp3_cache_at!=UINT64_MAX&&s.mp3_cache_gen==st.cache_generation);
    unsigned blocked=s.mp3_cache_headers;uint64_t blocked_at=s.mp3_cache_at;
    (void)myy_wav_index_cached(&s);assert(s.mp3_cache_headers==blocked&&s.mp3_cache_at==blocked_at&&st.commands==commands);
    memcpy(st.line,old_lines,sizeof old_lines);st.volume=vol_before;
    ++st.cache_generation;
    (void)myy_wav_index_cached(&s);assert(s.mp3_cache_gen==st.cache_generation&&st.commands==commands&&s.frames==cursor);
    puts("PASS MP3 same-cursor cache-generation retry, no backend reads");
    before=0;
    do{assert(!myy_wav_read(&s,raw,slots,&got));assert(before*s.info.align+got*s.info.align<=n);assert(!memcmp(raw,full_pcm+before*s.info.align,got*s.info.align));before=s.frames;
        commands=st.commands;(void)myy_wav_index_cached(&s);assert(commands==st.commands);
    }while(got);
    assert(before*s.info.align==n&&s.mp3_indexed&&s.mp3_cache_headers>0);
    printf("PASS cache-only index headers=%u no backend reads; exact continuous PCM and EOF\n",s.mp3_cache_headers);
    myy_wav_close(&s);assert(!myy_wav_open(&s,&st));
    assert(s.mp3_indexed&&s.mp3_index_reused&&!s.mp3_index_reads&&!s.mp3_estimated);
    uint64_t reused_target=0;assert(!myy_wav_seek_index(&s,800,&reused_target)&&!s.mp3_indexing&&!s.mp3_index_reads);
    suffix_check(&s,reused_target,n);
    puts("PASS complete index reused across reopen, exact PCM suffix");
    myy_wav_close(&s);
    /* A different first cluster is a distinct file, even with identical
     * size, contents and audio format. No media mutation after mount. */
    fs_entry other={.first=1000,.size=bytes,.valid=bytes,.contiguous=true,.name="OTHER.MP3"};
    assert(!myy_wav_open_entry(&s,&st,&other)&&!s.mp3_indexed&&!s.mp3_index_reused);
    uint64_t other_target=0;do{assert(!myy_wav_seek_index(&s,174,&other_target));}while(s.mp3_indexing);
    assert(!s.mp3_indexed&&s.mp3_index_reads);
    myy_wav_close(&s);assert(!myy_wav_open(&s,&st)&&s.mp3_index_reused&&s.mp3_indexed);
    puts("PASS different file identity rejects reuse; incomplete index preserves prior complete entry");
    myy_wav_close(&s);assert(!myy_wav_open_entry(&s,&st,&other)&&s.mp3_index_reused&&!s.mp3_indexed&&s.mp3_estimated);
    uint64_t other_reopen=0;assert(!myy_wav_seek_index(&s,174,&other_reopen)&&other_reopen==other_target&&!s.mp3_indexing&&!s.mp3_index_reads);
    while(s.frames<other_reopen)assert(!myy_wav_discard_frame(&s,other_reopen,raw));
    assert(!myy_wav_read(&s,raw,slots,&got)&&got&&!memcmp(raw,full_pcm+other_reopen*s.info.align,got*s.info.align));
    puts("PASS separate complete/partial slots coexist with exact PCM");
    myy_wav_close(&s);assert(!st_mount(&st,0,capacity,blocks,cache,32));
    assert(!myy_wav_open(&s,&st)&&!s.mp3_indexed&&!s.mp3_index_reused);
    puts("PASS remount invalidates recent index");
    assert(!myy_wav_read(&s,raw,slots,&got)&&got);
    uint64_t restart=UINT64_MAX;assert(!myy_wav_seek_index(&s,0,&restart)&&!restart&&!s.frames&&!s.mp3_indexing&&!s.mp3_indexed&&!s.mp3_index_reads);
    /* Intermediate target only requires its verified prefix. Compare PCM
     * with the sequential decode, then require exact duration at 1000. */
    uint64_t provisional=s.info.frames,partial=0;unsigned partial_polls=0;
    /* Start a full scan, then retarget to the verified prefix before EOF. */
    uint64_t pending_end=0;assert(!myy_wav_seek_index(&s,1000,&pending_end)&&s.mp3_indexing);
    do{assert(!myy_wav_seek_index(&s,174,&partial));assert(++partial_polls<100);}while(s.mp3_indexing);
    assert(partial==provisional*174u/1000u&&s.mp3_estimated&&!s.mp3_indexed&&s.mp3_index_reads);
    unsigned partial_reads=s.mp3_index_reads;
    while(s.frames<partial)assert(!myy_wav_discard_frame(&s,partial,raw));
    assert(!myy_wav_read(&s,raw,slots,&got)&&got);
    assert(!memcmp(raw,full_pcm+partial*s.info.align,got*s.info.align));
    /* Retarget backwards, already verified, without extra storage scan. */
    uint64_t back=0;assert(!myy_wav_seek_index(&s,100,&back)&&!s.mp3_indexing&&s.mp3_index_reads==partial_reads);
    assert(back==provisional*100u/1000u);
    /* Close/reopen with only an on-demand prefix. A different entry must
     * not acquire it; the same read-only mount may restore it without
     * scanning again, but cannot promote estimated duration to exact. */
    myy_wav_close(&s);
    assert(!myy_wav_open_entry(&s,&st,&other)&&!s.mp3_index_reused&&!s.mp3_indexed);
    myy_wav_close(&s);assert(!myy_wav_open(&s,&st));
    assert(s.mp3_index_reused&&!s.mp3_indexed&&s.mp3_estimated&&!s.mp3_index_reads);
    uint64_t reopened=0;assert(!myy_wav_seek_index(&s,174,&reopened)&&reopened==partial&&!s.mp3_indexing&&!s.mp3_index_reads);
    while(s.frames<reopened)assert(!myy_wav_discard_frame(&s,reopened,raw));
    assert(!myy_wav_read(&s,raw,slots,&got)&&got&&!memcmp(raw,full_pcm+reopened*s.info.align,got*s.info.align));
    puts("PASS partial demand index reused across reopen; zero new index reads, exact PCM, estimated duration");
    uint64_t end=0;unsigned end_polls=0;
    do{assert(!myy_wav_seek_index(&s,1000,&end));assert(++end_polls<100);}while(s.mp3_indexing);
    assert(s.mp3_indexed&&!s.mp3_estimated&&s.mp3_index_reads>0);
    assert(end==n/s.info.align-1u);
    printf("PASS on-demand prefix reads=%u full_reads=%u exact EOF retarget\n",partial_reads,partial_reads+s.mp3_index_reads);
    unsigned positions[]={800,100,950,0,1000,600};
    for(unsigned i=0;i<sizeof positions/sizeof positions[0];i++){
        uint64_t target=0;unsigned polls=0;
        do{assert(!myy_wav_seek_index(&s,positions[i],&target));polls++;assert(polls<100);}while(s.mp3_indexing);
        assert(s.mp3_indexed&&!s.mp3_estimated);printf("index_polls=%u index_reads=%u ",polls,s.mp3_index_reads);
        assert(s.frames<=target);suffix_check(&s,target,n);
    }
    myy_wav_close(&s);assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(!myy_wav_open(&s,&st));
    do{assert(!myy_wav_seek_index(&s,174,&partial));}while(s.mp3_indexing);
    assert(!s.mp3_indexed&&s.mp3_index_reads);myy_wav_close(&s);
    assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(!myy_wav_open(&s,&st));
    assert(!s.mp3_index_reused&&!s.mp3_indexed&&s.mp3_estimated);
    puts("PASS remount invalidates partial index");
    /* Listening-only prefix survives close/reopen without explicit seek.
     * A brief audition of another file cannot evict the longer prefix. */
    while(s.frames<96u*1152u)assert(!myy_wav_read(&s,raw,slots,&got)&&got);
    assert(!s.mp3_index_reads&&!s.mp3_indexed);
    myy_wav_close(&s);
    assert(!myy_wav_open_entry(&s,&st,&other)&&!s.mp3_index_reused);
    while(s.frames<40u*1152u)assert(!myy_wav_read(&s,raw,slots,&got)&&got);
    myy_wav_close(&s);assert(!myy_wav_open(&s,&st));
    assert(s.mp3_index_reused&&!s.mp3_indexed&&s.mp3_estimated&&!s.mp3_index_reads);
    uint64_t listen_target=0;assert(!myy_wav_seek_index(&s,100,&listen_target)&&!s.mp3_indexing&&!s.mp3_index_reads);
    while(s.frames<listen_target)assert(!myy_wav_discard_frame(&s,listen_target,raw));
    assert(!myy_wav_read(&s,raw,slots,&got)&&got&&!memcmp(raw,full_pcm+listen_target*s.info.align,got*s.info.align));
    puts("PASS listening-only prefix retained, short audition cannot evict; exact PCM, zero index reads");
    myy_wav_close(&s);
    assert(!myy_wav_open_entry(&s,&st,&other)&&s.mp3_index_reused&&!s.mp3_indexed);
    uint64_t short_target=0;assert(!myy_wav_seek_index(&s,40,&short_target)&&!s.mp3_indexing&&!s.mp3_index_reads);
    while(s.frames<short_target)assert(!myy_wav_discard_frame(&s,short_target,raw));
    assert(!myy_wav_read(&s,raw,slots,&got)&&got&&!memcmp(raw,full_pcm+short_target*s.info.align,got*s.info.align));
    myy_wav_close(&s);
    /* A failed opening must not publish the preceding source's offsets. */
    fs_entry bad={.first=800,.size=bytes,.valid=bytes,.contiguous=true,.name="BAD.MP3"};
    assert(myy_wav_open_entry(&s,&st,&bad)!=WAV_OK&&!s.live&&!s.mp3_fast);
    assert(!myy_wav_open(&s,&st)&&s.mp3_index_reused&&!s.mp3_indexed);
    myy_wav_close(&s);
    puts("PASS two listening prefixes coexist; failed open cannot publish stale offsets");
    return 0;
}
