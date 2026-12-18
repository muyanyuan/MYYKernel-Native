#include <assert.h>
#include <stdio.h>
#include "hires_qualification.h"
int main(void){
    unsigned f;
    /* Replay actual .51 cancel, seek cancel, then suffix cancel. */
    myy_hires_audit a={.expected=116735173,.decoded=10844416,.produced=10844416,
        .retired=10829824,.completed=42304,.verified=42304,.core1=41846,.assist=458,
        .crc_equal=true,.owner_ok=true,.md5=1,.result=4};
    assert(myy_hires_qualify(&a,&f)==MYQ_CANCEL&&!f);
    a.decoded=a.produced=1413120;a.retired=1400576;a.completed=a.verified=5471;
    a.core1=5402;a.assist=65;a.tail=4;
    assert(myy_hires_qualify(&a,&f)==MYQ_CANCEL&&!f);
    a.offset=51480211;a.decoded=53586067;a.produced=2105856;a.retired=2096128;
    a.completed=a.verified=8188;a.core1=7859;a.assist=325;a.tail=4;a.md5=4;
    assert(myy_hires_qualify(&a,&f)==MYQ_CANCEL&&!f);
    /* Synthetic full 64-bit source with a partial final block. */
    myy_hires_audit ok={.expected=UINT64_C(4294967297),.decoded=UINT64_C(4294967297),
        .produced=UINT64_C(4294967297),.retired=UINT64_C(4294967297),
        .completed=16777217,.verified=16777217,.core1=16777000,.assist=200,.tail=17,
        .crc_equal=true,.owner_ok=true,.rate_ok=true,.md5=2,.result=2};
    assert(myy_hires_qualify(&ok,&f)==MYQ_PASS&&!f);
    for(unsigned mask=1;mask<256;mask++){
        a=ok;
        if(mask&MYQ_COVERAGE)a.tail--;
        if(mask&MYQ_CRC)a.crc_equal=false;
        if(mask&MYQ_IO)a.underrun=1;
        if(mask&MYQ_ACCOUNT)a.produced++;
        if(mask&MYQ_LENGTH)a.expected++;
        if(mask&MYQ_MD5)a.md5=3;
        if(mask&MYQ_TRAILING)a.trailing=1;
        if(mask&MYQ_PACE)a.rate_ok=false;
        assert(myy_hires_qualify(&a,&f)==MYQ_FAIL&&(f&mask)==mask);
    }
    a=ok;a.md5=0;assert(myy_hires_qualify(&a,&f)==MYQ_UNVERIFIED&&!f);
    a.md5=1;assert(myy_hires_qualify(&a,&f)==MYQ_FAIL&&(f&MYQ_MD5));
    a=ok;a.offset=1;a.produced--;a.retired--;a.md5=4;
    assert(myy_hires_qualify(&a,&f)==MYQ_UNVERIFIED&&!f);
    a=ok;a.result=4;a.owner_ok=false;assert(myy_hires_qualify(&a,&f)==MYQ_FAIL&&(f&MYQ_COVERAGE));
    a=ok;a.result=5;assert(myy_hires_qualify(&a,&f)==MYQ_FAIL);
    puts("PASS 3 actual .51 audit replays, 255 fault masks, 64-bit length, partial EOF, absent/skipped MD5, owner failure");
}
