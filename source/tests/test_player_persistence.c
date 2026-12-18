#define MYY_WAV_TEST_MAIN wav_fixture_main
#include "test_wav.c"
#include "player_persistence.h"
static music_library a,b;
static uint8_t nor[PJ_BYTES],snapshot[PJ_BYTES];
static unsigned operations,cut,erases,writes;static bool fail_read;
static bool nor_read(void *x,unsigned off,void *p,unsigned n){(void)x;if(fail_read)return false;assert(off<=sizeof nor&&n<=sizeof nor-off);memcpy(p,nor+off,n);return true;}
static bool er(void *x,unsigned off,unsigned n){(void)x;assert(!(off&4095)&&!(n&4095)&&off<=sizeof nor&&n<=sizeof nor-off);if(++operations==cut){memset(nor+off,0xff,n/2);return false;}memset(nor+off,0xff,n);erases++;return true;}
static bool wr(void *x,unsigned off,const void *p,unsigned n){(void)x;assert(!(off&3)&&!(n&3)&&off<=sizeof nor&&n<=sizeof nor-off);const uint8_t *s=p;bool stop=++operations==cut;unsigned k=stop?n/2:n;for(unsigned i=0;i<k;i++){assert((nor[off+i]&s[i])==s[i]);nor[off+i]&=s[i];}if(stop)return false;writes++;return true;}
static const pj_io io={0,sizeof nor,nor_read,er,wr};
static void add(music_library *m,const char *p,uint64_t size){fs_entry e={.first=5,.size=size,.valid=size};assert(strlen(p)<sizeof e.name);strcpy(e.name,p);assert(ml_add(m,&e));}
static void verify_fixture(void){
    reset();exboot(0);w32(at(24)+8,0xffffffff);w32(at(24)+12,0xffffffff);w32(at(24)+16,0xffffffff);
    const uint16_t fa[]={'A'},fb[]={'B'},song[]={0x97f3,0x697d,'.','w','a','v'},extra[]={'n','.','w','a','v'};
    exset(at(600),fa,1,3,512,512,3,true);exset(at(600)+96,fb,1,4,512,512,3,true);
    exset(at(601),song,6,10,1024,1024,3,false);exset(at(602),song,6,11,2048,2048,3,false);
    st_service st={0};assert(!st_mount(&st,0,capacity,blocks,cache,32));assert(ml_start(&a,&st.volume));
    while(!a.done){ml_step(&a,myy_source_format);}assert(a.count==2);assert(!strcmp(ml_path(&a,0),"A/音楽.wav"));assert(!strcmp(ml_path(&a,1),"B/音楽.wav"));assert(!strcmp(ml_name(&a,1),"音楽.wav"));
    memset(nor,0xff,sizeof nor);assert(mp_catalog_save(&a,&io,7,9));assert(mp_catalog_restore(&b,&io,7,9,myy_source_format));assert(b.cached&&b.done&&b.visited==0&&b.count==2&&!b.tracks[0].first);
    fs_entry item;assert(mlc_entry(&b,&st.volume,1,&item,0)&&item.first==11&&item.size==2048);
    mp_verify v;mp_verify_start(&v,&st.volume);while(!v.done){mp_verify_step(&v,&b,myy_source_format);}assert(!v.changed&&!v.error&&b.tracks[0].first==10&&b.tracks[1].first==11);
    st.volume.cache_ok=false;for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;unsigned before=st.commands;assert(mlc_entry(&b,&st.volume,0,&item,0)&&item.first==10&&st.commands==before);
    puts("PASS idle verification warms exact current-mount locators; subsequent opens skip directory traversal");
    exset(at(602)+96,extra,5,12,1000,1000,3,false);st.volume.cache_ok=false;for(unsigned i=0;i<ST_LINES;i++)st.line[i].valid=false;
    mp_verify_start(&v,&st.volume);while(!v.done){mp_verify_step(&v,&b,myy_source_format);}assert(v.changed&&!v.error);
    assert(ml_start(&a,&st.volume));while(!a.done){ml_step(&a,myy_source_format);}assert(a.count==3);
    assert(mp_catalog_save(&a,&io,7,9));assert(mp_catalog_restore(&b,&io,7,9,myy_source_format)&&b.count==3);
    puts("PASS actual recursive exFAT full paths, same basename, automatic snapshot restore, current locator, added-file verification/rebuild");
}
int main(void){
    verify_fixture();
    memset(nor,0xff,sizeof nor);a.count=a.name_used=a.depth=0;a.done=true;a.limited=false;a.error=FS_OK;
    for(unsigned i=0;i<718;i++){char p[96];snprintf(p,sizeof p,"Music/日本語/Track-%04u.wav",i);add(&a,p,10000u+i);}
    assert(mp_catalog_save(&a,&io,1,2));assert(mp_catalog_restore(&b,&io,1,2,myy_source_format));assert(b.count==718&&b.visited==0&&b.name_used==a.name_used&&!memcmp(a.names,b.names,a.name_used));assert(!mp_catalog_restore(&b,&io,1,3,myy_source_format));
    mp_state s={mp_track_id(&a,510),mp_track_id(&a,508),0,3,729,145,200},q;
    assert(mp_state_save(&io,1,2,&s)&&mp_state_restore(&io,1,2,&q));assert(q.volume==0&&q.mode==3&&q.pos==729&&q.seconds==145&&q.duration==200&&mp_find(&b,q.selected)==510&&mp_find(&b,q.browse)==508);
    unsigned prev=erases;assert(mp_state_save(&io,1,2,&s)&&erases==prev);assert(!mp_state_restore(&io,1,3,&q));
    mp_state newer=s;newer.volume=10;newer.pos=190;newer.seconds=38;
    memcpy(snapshot,nor,sizeof nor);operations=0;assert(mp_state_save(&io,1,2,&newer));unsigned count=operations;
    for(unsigned i=1;i<=count;i++){memcpy(nor,snapshot,sizeof nor);operations=0;cut=i;assert(!mp_state_save(&io,1,2,&newer));assert(mp_state_restore(&io,1,2,&q)&&q.pos==s.pos);}
    cut=0;memcpy(nor,snapshot,sizeof nor);assert(mp_state_save(&io,1,2,&newer));assert(mp_state_restore(&io,1,2,&q)&&q.pos==190&&q.volume==10);
    printf("PASS %u state transaction cut points, unchanged-state no erase, zero/max volume, card binding, progress and browsing identity\n",count);
    memcpy(snapshot,nor,sizeof nor);add(&a,"Music/new.wav",800);operations=0;assert(mp_catalog_save(&a,&io,1,2));count=operations;
    for(unsigned i=1;i<=count;i++){memcpy(nor,snapshot,sizeof nor);operations=0;cut=i;assert(!mp_catalog_save(&a,&io,1,2));assert(mp_catalog_restore(&b,&io,1,2,myy_source_format)&&b.count==718);}
    cut=0;memcpy(nor,snapshot,sizeof nor);fail_read=true;prev=erases;assert(!mp_catalog_save(&a,&io,1,2)&&erases==prev);fail_read=false;
    assert(mp_catalog_save(&a,&io,1,2));assert(mp_catalog_restore(&b,&io,1,2,myy_source_format)&&b.count==719);
    pj_record r=pj_latest(&io,PJ_LIBRARY,1,2,true);assert(r.valid);nor[r.base+PJ_HEADER+16]^=1;assert(mp_catalog_restore(&b,&io,1,2,myy_source_format)&&b.count==718);
    printf("PASS %u catalog transaction cut points, corrupt newest fallback, I/O read failure refuses erase, 718/719 tracks\n",count);
    /* reorder catalog: use full path + size rather than previous array index */
    a.count=a.name_used=a.depth=0;add(&a,"Music/other.wav",100);add(&a,"Music/日本語/Track-0510.wav",10510);assert(mp_find(&a,s.selected)==1);assert(mp_find(&a,s.browse)==MP_NONE);
    add(&a,"Music/日本語/Track-0510.wav",10510);assert(mp_find(&a,s.selected)==MP_NONE);
    puts("PASS reorder/deletion/ambiguous identity handling; no cluster data persisted");
    return 0;
}
