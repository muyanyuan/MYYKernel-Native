/* Actual private-bank retry, with deterministic 24-bit verbatim frames and
 * resident-cache publication mocked. No asynchronous hardware is assumed. */
#define main prior_main
#include "test_legacy_flac_prime.c"
#undef main
static void prepare_miss(void){
    setup(false,2,false);unsigned got=0;
    assert(bits==24u&&src.info.rate==48000u&&src.flac_max_block==4096u);
    assert(!myy_wav_read(&src,raw,slots,&got)&&got==256u);verify(0,got);
    assert(src.frame_count-src.frame_pos>=1024u);
    for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    st.volume.cache_ok=false;
    unsigned before=calls;
    for(unsigned i=0;i<100u&&!src.flac_early_misses;i++){
        (void)myy_wav_early_prime_step(&src);assert(calls==before);
    }
    assert(src.flac_early_misses==1u&&src.flac_early_attempts==1u&&src.flac_early_retry_pending&&!src.flac_early_pending&&!src.flac_early_count);
    assert(!myy_wav_early_prime_ready(&src));
    assert(!myy_wav_early_prime_step(&src)&&src.flac_early_attempts==1u&&calls==before);
}
static void complete(void){
    unsigned got=0;
    while(src.frames<frames){unsigned before=(unsigned)src.frames;assert(!myy_wav_read(&src,raw,slots,&got)&&got);verify(before,got);}
    assert(src.flac_md5_status==2u);myy_wav_close(&src);
}
int main(int argc,char **argv){
    assert(argc==3);encoded=load(argv[1],&encoded_n);expected=load(argv[2],&expected_n);
    prepare_miss();
    /* Publish real data covering the second frame. No live cursor mutation. */
    for(unsigned i=0;i<ST_LINES;i++){
        uint64_t base=HEAP+i*32u;assert(backend(0,base,32u,cache+i*ST_LINE_BYTES));
        st.line[i]=(st_line){base,32u,true};st.cache_generation++;
    }
    unsigned before=calls;assert(myy_wav_early_prime_ready(&src));
    for(unsigned i=0;i<100u&&!src.flac_early_count;i++){
        (void)myy_wav_early_prime_step(&src);assert(calls==before&&src.frames==256u);
    }
    assert(src.flac_early_count==4096u&&src.flac_early_retries==1u&&src.flac_early_hits==1u&&src.flac_early_attempts==2u);
    complete();puts("PASS new resident line permits one private-bank retry, no demand I/O, exact PCM and MD5");
    prepare_miss();
    /* Unrelated publication: retry still misses, never spin on same frame. */
    st.cache_generation++;before=calls;
    for(unsigned i=0;i<10u;i++){
        st.cache_generation++;
        assert(!myy_wav_early_prime_step(&src)&&calls==before);
        assert(!myy_wav_early_prime_ready(&src));
    }
    assert(src.flac_early_misses==1u&&src.flac_early_retries==0u&&src.flac_early_retry_pending);
    assert(calls==before&&src.flac_early_attempts==1u);complete();
    puts("PASS unrelated publications do not restart private decode, exact demand fallback and MD5");
    /* Complete a partially decoded bank on demand. The legacy path must
     * not erase partial private progress at the consumed-frame boundary. */
    setup(false,2,false);unsigned got=0;
    assert(!myy_wav_read(&src,raw,slots,&got)&&got==256u);verify(0,got);
    for(unsigned i=0;i<ST_LINES;i++){
        uint64_t base=HEAP+i*32u;assert(backend(0,base,32u,cache+i*ST_LINE_BYTES));
        st.line[i]=(st_line){base,32u,true};st.cache_generation++;
    }
    before=calls;assert(myy_wav_early_prime_step(&src));
    assert(src.flac_early_pending&&!src.flac_early_count&&calls==before);
    while(src.frames<4096u){unsigned at=(unsigned)src.frames;assert(!myy_wav_read(&src,raw,slots,&got)&&got);verify(at,got);}
    assert(src.flac_early_pending&&!myy_wav_legacy_prime(&src));
    /* Drop all physical cache lines; demand may issue real reads, unlike
     * speculation. Existing private input bytes are already verified. */
    for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    st.volume.cache_ok=false;
    assert(!myy_wav_read(&src,raw,slots,&got)&&got);verify(4096u,got);
    assert(src.flac_early_demand==1u&&!src.flac_early_pending&&!src.flac_early_count&&!src.flac_early_drops);
    complete();puts("PASS partial private-bank demand resume with cache eviction, exact PCM and MD5");
    free(encoded);free(expected);return 0;
}
