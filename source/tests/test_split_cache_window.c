/* Use production private helper, exercising a previous window and a new
 * physical line without moving file or volume state. */
#define main fs_fixture_main
#include "test_fs_ro.c"
#undef main
#include "../ports/s31/wav_source.c"
static uint8_t cache[ST_LINES*ST_LINE_BYTES],output[4096];
static bool backend(void *ctx,uint64_t l,unsigned n,uint8_t *p){for(unsigned i=0;i<n;i++)if(!rd(ctx,l+i,p+i*512u))return false;return true;}
int main(void){
    reset();exboot(0);w32(at(24)+8,0xffffffff);
    const uint16_t filename[]={'S','P','L','I','T','.','F','L','A','C'};
    exset(at(600),filename,10,3,40000,40000,3,false);
    for(unsigned i=0;i<80;i++)for(unsigned j=0;j<512;j++)at(601+i)[j]=(uint8_t)(i*13u+j*7u);
    st_service st={0};assert(!st_mount(&st,0,capacity,backend,cache,32));
    fs_dir dir;fs_entry ent;assert(!fs_root(&st.volume,&dir)&&!fs_next(&dir,&ent));
    myy_wav_source src={.service=&st,.live=true};assert(!st_open(&st,&ent,&src.handle));
    /* Previous window ends exactly at physical line boundary 640. */
    unsigned boundary=(640u-601u)*512u;
    file_window.owner=&st;file_window.handle=src.handle;file_window.off=boundary-4096u;file_window.count=4096u;
    for(unsigned i=0;i<8;i++)memcpy(file_window.data+i*512u,at(632+i),512u);
    for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    assert(backend(0,640,32,cache));st.line[0]=(st_line){640,32,true};
    unsigned before=reads,commands=st.commands;fs_file old=st.slot[src.handle&3u].file;
    for(unsigned prefix=1;prefix<4096;prefix+=127){
        uint64_t off=boundary-prefix;
        assert(!st_read_cached_at(&st,src.handle,off,output,4096));
        assert(cache_read_split(&src,off,output,4096));
        for(unsigned j=0;j<4096;j++){unsigned pos=(unsigned)off+j;assert(output[j]==(uint8_t)(pos/512u*13u+pos%512u*7u));}
        assert(reads==before&&st.commands==commands&&!memcmp(&old,&st.slot[src.handle&3u].file,sizeof old));
    }
    st.line[0].valid=false;
    assert(!cache_read_split(&src,boundary-100,output,4096)&&reads==before);
    assert(!st_close(&st,src.handle));assert(!cache_read_split(&src,boundary-100,output,100));
    uint32_t fresh;assert(!st_open(&st,&ent,&fresh)&&fresh!=src.handle);assert(!cache_read_split(&src,boundary-100,output,100));
    st_offline(&st);assert(!cache_read_split(&src,boundary-100,output,100));
    puts("PASS 33 split cache windows, no demand I/O or cursor movement; missing suffix, stale handle and offline rejection");
}
