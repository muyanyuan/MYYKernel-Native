#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/test.c" <<'C'
#define MYY_WAV_TEST_MAIN wav_fixture_main
#include "test_wav.c"
#include "player_persistence.h"
#include "play_order.h"
#include "ui_desktop.h"
#define LCD_EXT
#define esp_rom_printf printf
static music_library catalog;
static myy_play_order media_order;
static myy_desktop desktop;
static unsigned media_mode,media_level=1,track_index,media_request,media_skip_req,media_skip_left;
static bool media_skip_auto,catalog_started,catalog_reported,track_started;
static unsigned media_tail_skips;
enum {MEDIA_NONE,MEDIA_PLAY,MEDIA_PREV,MEDIA_NEXT,MEDIA_STOP,MEDIA_PICK,MEDIA_SEEK};
/* Ordinary-media scenarios start after the independent marker scan. The
 * marker-specific path is tested by check_sd_music_test.sh. */
static bool sd_test_scanned=true,sd_test_active;
static unsigned sd_test_entries;
static fs_dir sd_test_dir;
static fs_entry sd_test_entry;
bool myy_s31_source_start_sd_test(const fs_entry *e){(void)e;assert(!"unexpected marker in ordinary playback fixture");return false;}

static bool active,seek,paused;
static unsigned progress,result,starts,start_pos,start_level;
static uint32_t clock_now;
static st_service storage;
static uint8_t prime[ST_PRIME_LINES*ST_LINE_BYTES];
static uint8_t nor[PJ_BYTES];
static bool nr_read(void *x,unsigned off,void *p,unsigned n){(void)x;assert(off<=sizeof nor&&n<=sizeof nor-off);memcpy(p,nor+off,n);return true;}
static bool nr_erase(void *x,unsigned off,unsigned n){(void)x;assert(off<=sizeof nor&&n<=sizeof nor-off);memset(nor+off,0xff,n);return true;}
static bool nr_write(void *x,unsigned off,const void *p,unsigned n){(void)x;assert(off<=sizeof nor&&n<=sizeof nor-off);const uint8_t *b=p;for(unsigned i=0;i<n;i++){assert((nor[off+i]&b[i])==b[i]);nor[off+i]&=b[i];}return true;}
static const pj_io io={0,sizeof nor,nr_read,nr_erase,nr_write};
const pj_io *myy_player_flash_io(void){return &io;}
st_service *myy_sd_resident_service(void){return &storage;}
bool myy_sd_resident_async_recover_idle(void){return false;}
bool myy_sd_resident_identity(uint32_t *a,uint32_t *b){*a=1;*b=2;return true;}
uint32_t myy_s31_wall_cycles(void){return clock_now;}
void myy_rwdt_feed(void){}
bool myy_s31_wav_active(void){return active;}
bool myy_s31_source_seeking(void){return seek;}
bool myy_s31_source_paused(void){return paused;}
static unsigned ahead_calls,ahead_first;
bool myy_s31_source_ahead_ready(void){return active&&!paused&&!seek;}
void myy_s31_source_ahead(const fs_entry *e){ahead_calls++;ahead_first=e?e->first:0;}
unsigned myy_s31_stream_state(void){return active?1:2;}
unsigned myy_s31_source_progress(void){return progress;}
unsigned myy_s31_source_seconds(void){return progress/10u;}
unsigned myy_s31_source_duration(void){return 100u;}
unsigned myy_s31_source_result(void){return result;}
void myy_s31_source_pause(void){paused=!paused;}
void myy_s31_stream_cancel(void){active=seek=false;result=4;}
bool myy_s31_source_seek(const fs_entry *e,unsigned p){(void)e;progress=p;return true;}
bool myy_s31_source_start_entry_at_level(const fs_entry *e,unsigned pos,unsigned level){assert(e->first);start_pos=pos;progress=pos;start_level=level;starts++;active=true;return true;}
bool myy_s31_source_start_entry_level(const fs_entry *e,unsigned level){return myy_s31_source_start_entry_at_level(e,0,level);}
C
sed -n '/^static bool sd_test_name(/,/^}/p' ports/s31/amoled_probe.c >> "$T/test.c"
echo "#if MYY_PERSIST_FLASH" >> "$T/test.c"
sed -n '/^#include "player_persistence.h"$/,/^\/\* Copy only visible rows/p' ports/s31/amoled_probe.c | sed '$d' >> "$T/test.c"
cat >> "$T/test.c" <<'C'
static void reboot_model(void){
    memset(&catalog,0,sizeof catalog);memset(&desktop,0,sizeof desktop);catalog_started=catalog_reported=track_started=false;track_index=media_mode=media_request=media_skip_req=media_skip_left=0;media_level=1;active=seek=paused=false;persist_io=0;persist_memory_valid=persist_written_valid=persist_verify_pending=persist_catalog_pending=persist_dirty=false;persist_pos=persist_seconds=persist_duration=0;progress=0;
}
int main(void){
    memset(nor,0xff,sizeof nor);reset();exboot(0);w32(at(24)+8,0xffffffff);const uint16_t aa[]={'a','.','w','a','v'},bb[]={'b','.','w','a','v'};exset(at(600),aa,5,3,1024,1024,3,false);exset(at(600)+96,bb,5,4,2048,2048,3,false);
    assert(!st_mount(&storage,0,capacity,blocks,cache,32));for(unsigned i=0;i<10;i++)media_poll();assert(catalog.done&&catalog.count==2&&!starts);persist_idle_tick();assert(pj_latest(&io,PJ_LIBRARY,1,2,true).valid);
    desktop.play_mode=3;media_level=0;desktop.list_pick=1;media_request=MEDIA_PICK;media_poll();assert(starts==1&&active&&track_index==1&&start_level==0);
    progress=729;media_request=MEDIA_STOP;media_poll();assert(!active&&persist_pos==729);persist_commit(true);assert(pj_latest(&io,PJ_STATE,1,2,true).valid);
    reboot_model();media_poll();assert(catalog.done&&catalog.cached&&catalog.visited==0&&track_index==1&&persist_pos==729&&persist_seconds==72&&persist_duration==100&&media_level==0&&media_mode==3&&!active&&starts==1);
    media_request=MEDIA_PLAY;media_poll();assert(active&&starts==2&&start_pos==729&&start_level==0);progress=811;media_request=MEDIA_STOP;media_poll();persist_commit(true);
    reboot_model();media_poll();assert(track_index==1&&persist_pos==811&&persist_seconds==81&&persist_duration==100&&!active&&starts==2);
    for(unsigned i=0;i<12;i++){persist_idle_tick();media_poll();}assert(!persist_verify_pending&&catalog.done&&catalog.count==2&&catalog.tracks[0].first&&catalog.tracks[1].first);
    st_prime_attach(&storage,prime);unsigned pc=storage.prime_reads;
    active=true;media_prime_idle();assert(!storage.prime[0].valid&&!storage.prime[1].valid&&storage.prime_reads==pc);
    active=false;seek=true;media_prime_idle();assert(!storage.prime[0].valid);seek=false;
    media_request=MEDIA_PLAY;media_prime_idle();assert(!storage.prime[0].valid);media_request=MEDIA_NONE;
    media_prime_idle();assert(storage.prime[0].valid&&!storage.prime[1].valid);media_prime_idle();assert(storage.prime[1].valid);
    pc=storage.prime_reads;media_prime_idle();assert(storage.prime_reads==pc);
    media_mode=MYY_ORDER_SEQUENCE;track_index=0;track_started=active=true;
    media_prime_active();assert(ahead_calls==1&&ahead_first==catalog.tracks[1].first);
    paused=true;media_prime_active();assert(ahead_calls==1);paused=false;
    media_request=MEDIA_SEEK;media_prime_active();assert(ahead_calls==1);media_request=MEDIA_NONE;
    catalog.tracks[1].first=0;media_prime_active();assert(ahead_calls==2&&!ahead_first);
    media_mode=MYY_ORDER_ONE;media_prime_active();assert(ahead_calls==3&&!ahead_first);
    active=false;media_prime_active();assert(ahead_calls==3);
    puts("PASS actual active prefetch admission: playback only, pending command/paused blocked, verified next locator, single repeat no speculative next");
    puts("PASS actual idle prefetch controller: one prefix per poll, active/seek/pending command blocked, repeated fill suppressed");
    puts("PASS actual extracted auto scan/save, reboot cached load, identity/volume/mode restore, no autoplay, explicit PLAY resume, idle verification and stop-save");
    return 0;
}
C
${CC:-cc} -DMYY_PERSIST_FLASH=1 -DMYY_NORMAL_PLAYER=1 -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 -I tests "$T/test.c" kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c -o "$T/test"
"$T/test"
