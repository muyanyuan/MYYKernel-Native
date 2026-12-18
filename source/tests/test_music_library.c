#define MYY_WAV_TEST_MAIN wav_fixture_main
#include "test_wav.c"
#include "music_library.h"
#include "ui_desktop.h"
static music_library library;
static unsigned tap(myy_desktop *d0,unsigned x,unsigned y,uint32_t ms){assert(myy_desktop_update(d0,(myy_touch){true,x,y},ms)==DESK_NONE);return myy_desktop_update(d0,(myy_touch){false,x,y},ms+20);}
int main(void){
    unsigned data=make_wave(48000,16,2,513,false);
    reset();exboot(0);w32(at(24)+8,0xffffffff);w32(at(24)+12,0xffffffff);
    const uint16_t folder[]={'M','u','s','i','c'},song[]={0x97f3,0x697d,'.','W','a','V'}, lyric[]={'a','.','l','r','c'},bad[]={'x','.','w','a','v'};
    exset(at(600),folder,5,3,512,512,1,true);
    exset(at(601),song,6,4,length,length,3,false);
    exset(at(601)+96,lyric,5,12,10,10,3,false);
    exset(at(601)+192,bad,5,13,0,0,3,false);
    for(unsigned i=0;i<length;i+=512)memcpy(at(602+i/512),wave+i,length-i<512?length-i:512);
    st_service st={0};assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(ml_start(&library,&st.volume));
    for(unsigned i=0;!library.done&&i<20;i++)ml_step(&library,myy_source_format);
    assert(library.done&&!library.error&&!library.limited&&library.count==1&&library.visited==4);
    assert(!strcmp(ml_name(&library,0),"音楽.WaV"));
    fs_entry selected;assert(ml_entry(&library,0,&selected));
    myy_wav_source src={0};assert(!myy_wav_open_entry(&src,&st,&selected));unsigned n,total=0;
    do{assert(!myy_wav_read(&src,raw_pcm,slots,&n));assert(!memcmp(raw_pcm,wave+data+total*4,n*4));total+=n;}while(n);
    assert(total==513);myy_wav_close(&src);assert(!src.live);assert(!myy_wav_open_entry(&src,&st,&selected));myy_wav_close(&src);
    assert(ml_move(0,3,-1)==2&&ml_move(2,3,1)==0&&ml_move(1,3,0)==1);
    library.done=false;library.count=ML_CAPACITY;assert(!ml_add(&library,&selected));assert(library.done&&library.limited&&library.limit_reason==ML_LIMIT_TRACKS);
    assert(ml_start(&library,&st.volume));library.visited=ML_BUDGET;ml_step(&library,myy_source_format);assert(library.done&&library.limited);
    assert(ml_start(&library,&st.volume));fail_lba=601;st.volume.cache_ok=false;for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    for(unsigned i=0;!library.done&&i<20;i++)ml_step(&library,myy_source_format);
    assert(library.done&&library.error==FS_IO&&!st.online);
    myy_desktop desk;myy_desktop_init(&desk);assert(tap(&desk,230,150,100)==DESK_OPEN);assert(myy_desktop_snapshot(&desk,270).progress==255);
    assert(tap(&desk,120,310,280)==DESK_PREV);assert(tap(&desk,230,310,320)==DESK_TONE);assert(tap(&desk,340,310,360)==DESK_NEXT);
    myy_desktop_scene before=myy_desktop_snapshot(&desk,400);desk.media_progress=500;desk.media_state=1;assert(myy_desktop_dirty(before,myy_desktop_snapshot(&desk,410)));
    /* Actual exFAT enumeration of 1024 files through contiguous subdirectory.
       The entry sets deliberately cross sector boundaries. */
    reset();exboot(0);w32(at(24)+8,0xffffffff);
    const unsigned many=1024,dir_bytes=(many*96u+32u+511u)&~511u;
    exset(at(600),folder,5,3,dir_bytes,dir_bytes,3,true);
    for(unsigned i=0;i<many;i++){
        uint16_t name16[9]={'T','0','0','0','0','.','w','a','v'};unsigned k=i;
        for(unsigned j=4;j>=1;j--){name16[j]=(uint16_t)('0'+k%10u);k/=10u;}
        uint8_t ent[96];exset(ent,name16,9,1000+i,1024,1024,3,false);
        unsigned off=i*96u;for(unsigned j=0;j<96;j++)at(601+(off+j)/512u)[(off+j)%512u]=ent[j];
    }
    assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(ml_start(&library,&st.volume));
    for(unsigned i=0;!library.done&&i<1100;i++)ml_step(&library,myy_source_format);
    assert(library.done&&!library.error&&!library.limited&&library.count==many&&library.visited==many+1u);
    assert(ml_entry(&library,1023,&selected)&&selected.first==2023&&!strcmp(selected.name,"T1023.wav"));
    puts("PASS actual exFAT 1024-song recursive enumeration (sector-crossing entry sets)");
    /* More than 512 real index records, exact locator and names across full capacity. */
    library.count=library.name_used=0;library.done=library.limited=false;library.limit_reason=0;
    for(unsigned i=0;i<ML_CAPACITY;i++){selected.first=i+2;selected.size=1234ull+i;selected.valid=1233ull+i;selected.contiguous=(i&1u)!=0;snprintf(selected.name,sizeof(selected.name),"音楽-%05u.flac",i);assert(ml_add(&library,&selected));}
    assert(library.count==ML_CAPACITY);assert(!library.limited);
    for(unsigned i=0;i<ML_CAPACITY;i++){fs_entry item;assert(ml_entry(&library,i,&item));assert(item.first==i+2&&item.size==1234ull+i&&item.valid==1233ull+i&&item.contiguous==((i&1u)!=0)&&!item.dir);char expected[32];snprintf(expected,sizeof expected,"音楽-%05u.flac",i);assert(!strcmp(item.name,expected));}
    assert(!ml_add(&library,&selected)&&library.limit_reason==ML_LIMIT_TRACKS);assert(!ml_entry(&library,ML_CAPACITY,&selected));
    library.count=0;library.name_used=ML_NAME_BYTES-1;library.done=library.limited=false;assert(!ml_add(&library,&selected)&&library.limit_reason==ML_LIMIT_NAMES&&library.count==0&&library.name_used==ML_NAME_BYTES-1);
    char preview[25];ml_preview("音楽-abc.flac",preview,sizeof preview);assert(!strcmp(preview,"?" "?-abc.flac"));
    desk.list_count=16384;desk.list_selected=512;assert(tap(&desk,335,98,420)==DESK_NONE&&desk.list_open&&desk.list_base==512);
    assert(myy_desktop_update(&desk,(myy_touch){true,200,280},450)==DESK_NONE);assert(myy_desktop_update(&desk,(myy_touch){true,200,220},470)==DESK_NONE);assert(myy_desktop_update(&desk,(myy_touch){false,200,220},490)==DESK_NONE&&desk.list_base==516);
    assert(tap(&desk,200,200,510)==DESK_PICK&&desk.list_pick==517&&!desk.list_open);
    desk.list_selected=0;assert(tap(&desk,335,98,540)==DESK_NONE);assert(tap(&desk,377,325,570)==DESK_NONE&&desk.list_base==16380);assert(tap(&desk,377,126,600)==DESK_NONE&&desk.list_base==0);assert(tap(&desk,120,98,630)==DESK_NONE&&!desk.list_open);
    desk.list_selected=16383;assert(tap(&desk,335,98,660)==DESK_NONE&&desk.list_base==0);assert(tap(&desk,230,360,670)==DESK_NONE&&desk.list_base==16380);
    assert(tap(&desk,200,350,690)==DESK_NONE&&desk.list_open);assert(tap(&desk,120,98,720)==DESK_NONE&&!desk.list_open);
    printf("PASS compact catalog %u records, %u bytes, name-pool limit, exact locator roundtrip, list swipe and selection\n",ML_CAPACITY,(unsigned)sizeof(library));
    puts("PASS normal library: recursive Unicode path, format filter, arbitrary entry stream/reopen, bounded scan, I/O fail-closed, wrap, touch controls and progress damage");
}
