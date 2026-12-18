#!/bin/sh
# Execute actual Core0 media_poll with deterministic hardware/service stubs.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/check.c" <<'C'
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "music_library_cache.h"
#include "player_flash.h"
#include "play_order.h"
#include "storage_ro.h"
#include "ui_desktop.h"
static myy_desktop desktop;
static music_library catalog;
static myy_play_order media_order;
static unsigned media_mode,media_level=1,last_level;
static unsigned track_index,media_request,media_skip_req,media_skip_left;
static bool media_skip_auto;
static unsigned media_tail_skips;
static bool catalog_started,catalog_reported,track_started;
enum {MEDIA_NONE,MEDIA_PLAY,MEDIA_PREV,MEDIA_NEXT,MEDIA_STOP,MEDIA_PICK,MEDIA_SEEK};
/* Ordinary-media scenarios start after the independent marker scan. The
 * marker-specific path is tested by check_sd_music_test.sh. */
static bool sd_test_scanned=true,sd_test_active;
static unsigned sd_test_entries;
static fs_dir sd_test_dir;
static fs_entry sd_test_entry;
bool myy_s31_source_start_sd_test(const fs_entry *e){(void)e;assert(!"unexpected marker in ordinary playback fixture");return false;}

static st_service st;
static bool available=true,active,paused,fail_stop,fail_start;
static unsigned result,starts,stops,skip_mask,seeks;static bool seeking;
#if MYY_WAV_CONTINUOUS
static bool cross_event;static unsigned cross_target,cross_invalidations,offered;
bool myy_s31_source_cross_take(unsigned *index){if(!cross_event)return false;cross_event=false;*index=cross_target;return true;}
void myy_s31_source_cross_offer(const fs_entry *e,unsigned index){if(e){assert(e==&catalog.scratch&&index<catalog.count&&!strcmp(e->name,ml_name(&catalog,index)));offered=index+1u;}else{cross_invalidations++;offered=0;}}
#endif
static unsigned ahead_calls;
bool myy_s31_source_ahead_ready(void){return active&&!paused;}
void myy_s31_source_ahead(const fs_entry *e){if(e)assert(e==&catalog.scratch);ahead_calls++;}
st_service *myy_sd_resident_service(void){return available?&st:0;}
void myy_rwdt_feed(void){}
#define esp_rom_printf printf
unsigned myy_source_format(const char *s){(void)s;return 1;}
bool myy_s31_wav_active(void){return active;}
bool myy_s31_source_seeking(void){return seeking;}
bool myy_s31_source_paused(void){return paused;}
bool myy_s31_source_seek(const fs_entry *e,unsigned pos){assert(e==&catalog.scratch&&pos==500);seeks++;active=false;seeking=true;return true;}
bool myy_s31_source_analog_active(void){return false;}
unsigned myy_s31_source_level_now(void){return 1;}
unsigned myy_s31_source_result(void){return result;}
void myy_s31_source_pause(void){paused=!paused;}
void myy_s31_stream_cancel(void){stops++;active=false;seeking=false;result=fail_stop?3:4;}
bool myy_s31_source_start_entry_level(const fs_entry *e,unsigned level){last_level=level;assert(e==&catalog.scratch);assert(!strcmp(e->name,ml_name(&catalog,track_index)));starts++;active=!fail_start&&!(skip_mask&(1u<<track_index));paused=false;result=fail_start?3:active?0:5;return active;}
C
sed -n '/^static bool sd_test_name(/,/^}/p' ports/s31/amoled_probe.c >> "$T/check.c"
sed -n '/^static void media_poll(void){/,/^}/p' ports/s31/amoled_probe.c >> "$T/check.c"
sed -n '/^static void media_prime_active(void){/,/^}/p' ports/s31/amoled_probe.c >> "$T/check.c"
cat >> "$T/check.c" <<'C'
int main(void){
    catalog_started=catalog.done=catalog_reported=true;
    fs_entry e={.first=2,.size=1,.valid=1,.name="a.wav"};assert(ml_add(&catalog,&e));e.first++;strcpy(e.name,"b.flac");assert(ml_add(&catalog,&e));e.first++;strcpy(e.name,"c.mp3");assert(ml_add(&catalog,&e));
    media_poll();assert(!active&&!starts);media_prime_active();assert(!ahead_calls);
    media_request=MEDIA_PLAY;media_poll();assert(active&&starts==1&&track_index==0);
    media_request=MEDIA_PLAY;media_poll();assert(active&&paused&&starts==1);
    media_request=MEDIA_PLAY;media_poll();assert(active&&!paused&&starts==1);
    media_request=MEDIA_NEXT;media_poll();assert(active&&starts==2&&stops==1&&track_index==1);
    active=false;result=2;media_poll();assert(active&&starts==3&&track_index==2);
    active=false;result=2;media_poll();assert(!active&&starts==3&&track_index==2);
    media_request=MEDIA_NEXT;media_poll();assert(active&&track_index==0&&starts==4);
    media_request=MEDIA_PREV;media_poll();assert(active&&track_index==2&&starts==5);
    media_request=MEDIA_STOP;media_poll();assert(!active&&starts==5);media_poll();assert(starts==5);
    media_request=MEDIA_PLAY;media_poll();assert(active&&starts==6);
    fail_stop=true;media_request=MEDIA_NEXT;media_poll();assert(!active&&starts==6&&result==3);
    fail_stop=false;fail_start=true;media_request=MEDIA_PLAY;media_poll();assert(!active&&starts==7);media_poll();assert(starts==7);
    fail_start=false;desktop.list_pick=1;media_request=MEDIA_PICK;media_poll();assert(active&&starts==8&&track_index==1);
    desktop.list_pick=3;media_request=MEDIA_PICK;media_poll();assert(active&&starts==8);
    available=false;media_request=MEDIA_PLAY;media_poll();assert(starts==8&&media_request==MEDIA_NONE);
    available=true;active=false;track_started=false;track_index=0;skip_mask=2;unsigned base=starts;
    media_request=MEDIA_PLAY;media_poll();assert(active&&starts==base+1);
    active=false;result=2;media_poll();assert(!active&&track_index==1&&media_skip_req==MEDIA_NEXT);
    media_poll();assert(active&&track_index==2&&starts==base+3);
    active=false;result=2;media_poll();assert(!active&&!media_skip_req); /* no wrap on EOF */
    skip_mask=7;track_index=0;base=starts;media_request=MEDIA_NEXT;media_poll();media_poll();media_poll();media_poll();assert(!active&&!media_skip_req&&starts==base+3);
    skip_mask=2;track_index=0;media_request=MEDIA_NEXT;media_poll();assert(media_skip_req==MEDIA_NEXT);base=starts;
    media_request=MEDIA_STOP;media_poll();media_poll();assert(starts==base&&!media_skip_req);
    desktop.list_pick=1;media_request=MEDIA_PICK;media_poll();base=starts;media_poll();assert(starts==base&&!media_skip_req);
    skip_mask=0;media_request=MEDIA_PLAY;media_poll();assert(active);active=false;result=3;base=starts;media_poll();media_poll();assert(starts==base&&!media_skip_req);
    media_request=MEDIA_PLAY;media_poll();assert(active);desktop.seek_pos=500;desktop.seek_index=track_index;
    media_request=MEDIA_SEEK;media_poll();assert(seeks==1&&seeking&&track_started&&!active);base=starts;
    media_poll();assert(seeking&&track_started&&starts==base);
    media_request=MEDIA_PLAY;media_poll();assert(seeking&&!paused);paused=true;media_request=MEDIA_PLAY;media_poll();assert(seeking&&!paused);
    media_request=MEDIA_SEEK;media_poll();assert(seeks==2&&seeking);media_request=MEDIA_NEXT;media_poll();assert(!seeking&&active&&starts==base+1);
    desktop.seek_index=(track_index+1)%catalog.count;media_request=MEDIA_SEEK;media_poll();assert(seeks==2&&active);
    /* Additional actual-controller mode/volume regressions. */
    media_request=MEDIA_STOP;media_poll();desktop.play_mode=MYY_ORDER_LOOP;desktop.list_pick=2;media_level=7;media_request=MEDIA_PICK;media_poll();assert(active&&track_index==2&&last_level==7);
    active=false;result=2;media_poll();assert(active&&track_index==0&&last_level==7);
    desktop.play_mode=MYY_ORDER_ONE;media_poll();active=false;result=2;base=starts;media_poll();assert(active&&track_index==0&&starts==base+1);
    media_level=0;media_request=MEDIA_NEXT;media_poll();assert(active&&track_index==1&&last_level==0);
    desktop.play_mode=MYY_ORDER_SHUFFLE;media_poll();unsigned first=track_index,seen=1u<<first;
    for(unsigned i=0;i<2;i++){active=false;result=2;media_poll();assert(active&&!(seen&(1u<<track_index)));seen|=1u<<track_index;}assert(seen==7);
    active=false;result=2;media_poll();assert(active&&track_index==first);
    media_request=MEDIA_PREV;media_poll();assert(track_index!=first);media_request=MEDIA_NEXT;media_poll();assert(track_index==first);
    skip_mask=7;media_request=MEDIA_NEXT;base=starts;for(unsigned i=0;i<4;i++)media_poll();assert(!active&&!media_skip_req&&starts==base+3);
    skip_mask=0;media_request=MEDIA_PLAY;media_poll();assert(active);active=false;result=3;base=starts;media_poll();assert(!active&&starts==base);
#if MYY_WAV_CONTINUOUS
    desktop.play_mode=MYY_ORDER_SEQUENCE;media_poll();desktop.list_pick=0;media_request=MEDIA_PICK;media_poll();assert(active&&track_index==0);
    base=starts;unsigned before=stops;cross_target=1;cross_event=true;media_poll();
    assert(active&&track_index==1&&starts==base&&stops==before&&!cross_event);
    active=false;result=2;media_poll();assert(active&&track_index==2&&starts==base+1);
    before=cross_invalidations;media_request=MEDIA_PLAY;media_poll();assert(cross_invalidations==before+1);
    desktop.play_mode=MYY_ORDER_SHUFFLE;media_poll();base=starts;before=stops;
    for(unsigned j=0;j<9;j++){unsigned old=media_order.cursor;uint32_t rng=media_order.rng;
        assert(po_cross_next(&media_order,track_index,catalog.count,media_mode,&cross_target));
        paused=false;unsigned calls=ahead_calls;media_prime_active();assert(ahead_calls==calls+1&&offered==cross_target+1u);
        assert(media_order.cursor==old&&media_order.rng==rng);cross_event=true;media_poll();
        assert(track_index==cross_target&&media_order.item[media_order.cursor]==track_index&&starts==base&&stops==before);
    }
    unsigned next;assert(po_cross_next(&media_order,track_index,catalog.count,media_mode,&next));
    active=false;result=2;media_poll();assert(active&&track_index==next&&starts==base+1);
    puts("PASS nine shuffled DMA boundary events, no restart, cursor commit and ordinary EOF fallback");
    puts("PASS actual media controller consumes DMA boundary without reopening, next EOF advances from new track, manual command invalidates candidate");
#endif
    puts("PASS four modes, shuffle cycle and reverse traversal, bounded rejected tracks, runtime fault stop, session volume including zero");
    puts("PASS seek dispatch, pending no autoplay, cancellation by NEXT, stale track reject");
    puts("PASS skip paths: EOF skips incompatible file, no wrap, bounded all rejected, STOP cancels pending, PICK no skip, runtime fault no advance");
    puts("PASS actual media controller: no boot autoplay, toggle, switch, EOF advance and end, wrap, stop, fault no auto-start, offline refusal");
}
C
for cross in 0 1; do
    ${CC:-cc} -DMYY_NORMAL_PLAYER=1 -DMYY_WAV_CONTINUOUS=$cross -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 "$T/check.c" kernel/fs_ro.c kernel/sd_native.c -o "$T/check"
    "$T/check"
done
