#define MYY_WAV_TEST_MAIN wav_fixture_main
#include "test_wav.c"
#include "music_library_cache.h"
static music_library library;
static uint8_t manifest[65536];
static unsigned cursor;
static void record(const char *path,uint64_t size){
    unsigned n=(unsigned)strlen(path);w16(manifest+cursor,n);w32(manifest+cursor+2,(uint32_t)size);w32(manifest+cursor+6,(uint32_t)(size>>32));memcpy(manifest+cursor+10,path,n);cursor+=10+n;
}
static void fixture(bool present,bool corrupt,bool missing,bool bad_size,bool bad_path){
    make_wave(48000,16,2,513,false);reset();exboot(0);w32(at(24)+8,0xffffffff);
    const uint16_t folder[]={'M','u','s','i','c'},other[]={'O','t','h','e','r'},song[]={0x97f3,0x697d,'.','W','a','V'},idx[]={'M','Y','Y','L','I','B','.','I','D','X'};
    cursor=16;memcpy(manifest,"MYYLIDX1",8);record(bad_path?"../音楽.WaV":"Music/音楽.WaV",length+bad_size);record("Other/音楽.WaV",length);w32(manifest+8,2);w32(manifest+12,sd_crc32(manifest+16,cursor-16)+(unsigned)corrupt);
    if(present)exset(at(600),idx,10,100,cursor,cursor,3,false);
    exset(at(600)+(present?96:0),folder,5,3,512,512,1,true);
    exset(at(600)+(present?192:96),other,5,20,512,512,1,true);
    if(!missing)exset(at(601),song,6,4,length,length,3,false);
    exset(at(618),song,6,21,length,length,3,false);
    for(unsigned i=0;i<length;i+=512){memcpy(at(602+i/512),wave+i,length-i<512?length-i:512);memcpy(at(619+i/512),wave+i,length-i<512?length-i:512);}
    memcpy(at(698),manifest,cursor);
}
static void scan(st_service *st){assert(!st_mount(st,0,capacity,blocks,cache,32));mlc_start(&library,&st->volume);for(unsigned i=0;i<100&&!library.done;i++)mlc_step(&library,&st->volume,myy_source_format);assert(library.done&&!library.error);}
int main(void){
    st_service st={0};fs_entry e;
    fixture(true,false,false,false,false);scan(&st);assert(library.cached&&library.cache_status==ML_CACHE_LOADED&&library.count==2&&library.visited==0&&library.cache_root_visits==1);
    assert(!strcmp(ml_name(&library,0),"音楽.WaV")&&!strcmp(ml_name(&library,1),"音楽.WaV"));assert(!ml_entry(&library,0,&e));
    assert(mlc_entry(&library,&st.volume,0,&e,0)&&e.first==4&&e.size==length);assert(mlc_entry(&library,&st.volume,1,&e,0)&&e.first==21);assert(ml_entry(&library,1,&e)&&e.first==21&&!strcmp(e.name,"音楽.WaV"));
    myy_wav_source src={0};assert(!myy_wav_open_entry(&src,&st,&e));myy_wav_close(&src);
    /* Fresh mount: actual file moved to another cluster, stale cluster not used. */
    fixture(true,false,false,false,false);const uint16_t song[]={0x97f3,0x697d,'.','W','a','V'};exset(at(601),song,6,40,length,length,3,false);scan(&st);assert(mlc_entry(&library,&st.volume,0,&e,0)&&e.first==40);
    fixture(true,false,true,false,false);scan(&st);assert(library.cached&&!mlc_entry(&library,&st.volume,0,&e,0));mlc_fallback(&library,&st.volume,ML_CACHE_STALE);for(unsigned i=0;i<100&&!library.done;i++)mlc_step(&library,&st.volume,myy_source_format);assert(library.done&&!library.cached&&library.count==1&&library.cache_status==ML_CACHE_STALE);
    fixture(true,false,false,true,false);scan(&st);assert(library.cached&&!mlc_entry(&library,&st.volume,0,&e,0));
    fixture(true,true,false,false,false);scan(&st);assert(!library.cached&&library.count==2&&library.cache_status==ML_CACHE_INVALID);
    fixture(true,false,false,false,true);scan(&st);assert(!library.cached&&library.count==2&&library.cache_status==ML_CACHE_INVALID);
    fixture(false,false,false,false,false);scan(&st);assert(!library.cached&&library.count==2&&library.cache_status==ML_CACHE_ABSENT);
    /* 718-song fixture, same library size as the device. Compare only modeled
       post-mount calls, not measured real SD speed. */
    reset();exboot(0);w32(at(24)+8,0xffffffff);
    const unsigned many=718,dir_bytes=(many*96u+32u+511u)&~511u;
    const uint16_t folder[]={'M','u','s','i','c'},idx[]={'M','Y','Y','L','I','B','.','I','D','X'};
    cursor=16;memcpy(manifest,"MYYLIDX1",8);
    exset(at(600),folder,5,3,dir_bytes,dir_bytes,3,true);
    for(unsigned i=0;i<many;i++){
        char path[32];snprintf(path,sizeof path,"Music/T%04u.wav",i);record(path,1024);
        uint16_t name16[9];for(unsigned j=0;j<9;j++)name16[j]=(uint8_t)path[6+j];
        uint8_t ent[96];exset(ent,name16,9,2000+i,1024,1024,3,false);
        unsigned off=i*96u;for(unsigned j=0;j<96;j++)at(601+(off+j)/512u)[(off+j)%512u]=ent[j];
    }
    w32(manifest+8,many);w32(manifest+12,sd_crc32(manifest+16,cursor-16));
    exset(at(600)+96,idx,10,500,cursor,cursor,3,false);
    for(unsigned i=0;i<cursor;i+=512)memcpy(at(1098+i/512),manifest+i,cursor-i<512?cursor-i:512);
    assert(!st_mount(&st,0,capacity,blocks,cache,32));unsigned before=st.commands;mlc_start(&library,&st.volume);unsigned steps=0;while(!library.done&&steps<2000){mlc_step(&library,&st.volume,myy_source_format);steps++;}
    assert(library.cached&&library.count==many&&library.visited==0);unsigned cached_steps=steps,cached_cmds=st.commands-before;
    assert(!st_mount(&st,0,capacity,blocks,cache,32));before=st.commands;assert(ml_start(&library,&st.volume));steps=0;while(!library.done&&steps<2000){ml_step(&library,myy_source_format);steps++;}
    assert(library.done&&!library.error&&library.count==many);printf("PASS 718-song mock: manifest bytes=%u, poll steps=%u vs %u, backend calls=%u vs %u (not real timings)\n",cursor,cached_steps,steps,cached_cmds,st.commands-before);
    assert(cached_steps<steps);
    puts("PASS actual exFAT manifest: no recursive scan, Unicode duplicate basenames, live path/locator resolution, real WAV open, changed cluster, deleted path, size mismatch, CRC and traversal rejection, absent/corrupt fallback");
}
