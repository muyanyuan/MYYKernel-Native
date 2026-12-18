#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "sd_host.h"
#define B(n) (1u<<(n))
typedef struct {uint32_t reg[129];union {sd_idmac_desc desc;sd_idmac_desc chain[8];};uint8_t bounce[16384];unsigned v2,cmds,reads,fail,acmd,pio_pos,pio_avail,pio_active;uint32_t last_arg;unsigned delays;bool stuck_reset,bad_status;} mock;
static void setbits(uint32_t *r,unsigned l,unsigned n,uint32_t v){for(unsigned j=0;j<n;j++)if(v&B(j))r[(l+j)/32]|=B((l+j)%32);}
static uint32_t rd(void *p,unsigned r){mock *m=p;assert(r<sizeof(m->reg));if(r==SH_STATUS&&m->pio_active)return m->pio_pos==m->pio_avail?B(2):((m->pio_avail-m->pio_pos)<<17);
    if(r==SH_FIFO){assert(m->pio_active&&m->pio_pos<m->pio_avail);uint32_t v=0;for(unsigned k=0;k<4;k++)v|=(uint32_t)(uint8_t)(4*m->pio_pos+k+m->last_arg)<<(8*k);if(m->fail!=13)m->pio_pos++;m->reg[SH_TBBCNT/4]=4*m->pio_pos;return v;}
    return m->reg[r/4];}
static void wr(void *p,unsigned r,uint32_t v){mock *m=p;assert(r<sizeof(m->reg));uint32_t *a=m->reg;
    if(r==SH_RINTSTS||r==SH_IDSTS){a[r/4]&=~v;return;}a[r/4]=v;
    if(r==SH_CTRL){if(v&2){m->pio_active=0;m->pio_pos=0;m->pio_avail=0;}if(!m->stuck_reset)a[r/4]&=~7u;return;}if(r==SH_BMOD){if(v&1)a[SH_DBADDR/4]=0;a[r/4]&=~1u;return;}if(r!=SH_CMD)return;
    assert(!(v&B(10))&&!(v&B(28)));a[r/4]&=~B(31);if(v&B(21))return;
    m->cmds++;unsigned cmd=v&63u;uint32_t arg=a[SH_CMDARG/4],res[4]={0};m->last_arg=arg;a[SH_RINTSTS/4]=B(2);
    switch(cmd){
    case 0:assert(v&B(15));break;
    case 8:if(!m->v2){a[SH_RINTSTS/4]=B(8);return;}res[0]=0x1aa;break;
    case 55:res[0]=32;break;
    case 41:assert(!(v&B(8)));assert((arg&B(30))==(m->v2?B(30):0));res[0]=0x00ff8000u|(m->v2?B(30):0);if(++m->acmd>=3&&m->fail!=2)res[0]|=B(31);break;
    case 2:assert(v&B(7));break;
    case 3:res[0]=0x12340000u;break;
    case 9:assert(arg==0x12340000u);if(m->v2){setbits(res,126,2,1);setbits(res,48,22,499999);}else{setbits(res,80,4,9);setbits(res,47,3,7);setbits(res,62,12,1023);}break;
    case 6:assert(arg==2);break;
    case 7:assert(arg==0x12340000u);break;
    case 13:res[0]=m->bad_status?0x800:0x900;break;
    case 16:assert(!m->v2&&arg==512);break;
    case 18:{unsigned bytes=a[SH_BYTCNT/4];assert(v&B(9));assert(v&B(12));assert(bytes>=1024&&bytes<=16384&&bytes%512==0);
        unsigned count=(bytes+2047)/2048;for(unsigned d=0;d<count;d++){unsigned off=d*2048;assert(m->chain[d].size==(bytes-off>2048?2048:bytes-off));assert(m->chain[d].buf==0x2000+off);assert(m->chain[d].next==(d+1<count?0x1000+(d+1)*16:0));assert(m->chain[d].flags==(B(31)|B(4)|(d==0?B(3):0)|(d+1==count?B(2):B(1))));}
        if(m->fail==16){a[SH_RINTSTS/4]|=B(7);break;}
        for(unsigned i=0;i<bytes;i++)m->bounce[i]=(uint8_t)(i+arg+i/512);
        for(unsigned d=0;d<count;d++){if(m->fail!=19||d!=0)m->chain[d].flags&=~B(31);}if(m->fail==20)m->chain[count-1].buf^=4;a[SH_RINTSTS/4]|=B(3)|(m->fail==17?0:B(14));a[SH_IDSTS/4]=B(1);a[SH_STATUS/4]=B(2);a[SH_TCBCNT/4]=bytes;a[SH_TBBCNT/4]=m->fail==18?bytes-4:bytes;break;}
    case 17:assert(v&B(9));assert(a[SH_BLKSIZ/4]==512&&a[SH_BYTCNT/4]==512);
        if(!(a[SH_CTRL/4]&(B(25)|B(5)))){
            assert(!(a[SH_BMOD/4]&B(7)));assert(a[SH_INTMASK/4]==(B(2)|B(3)|B(5)));assert(!(m->desc.flags&B(31)));m->pio_active=1;m->pio_pos=0;m->pio_avail=0;a[SH_TBBCNT/4]=0;a[SH_TCBCNT/4]=0;
            if(m->fail==8)a[SH_RINTSTS/4]|=B(11);
            break;
        }
        assert((m->desc.flags&(B(31)|B(4)|B(3)|B(2)|B(5)))==(B(31)|B(4)|B(3)|B(2)));assert(m->desc.size==512&&m->desc.buf==0x2000&&m->desc.next==0);assert(a[SH_DBADDR/4]==0x1000&&a[SH_BLKSIZ/4]==512&&a[SH_BYTCNT/4]==512);assert((a[SH_CTRL/4]&(B(25)|B(5)))==(B(25)|B(5)));assert(a[SH_BMOD/4]&B(7));assert((a[SH_IDINTEN/4]&0x336)==0x336);assert(!(a[SH_CTRL/4]&B(4)));
        if(m->fail==3){a[SH_RINTSTS/4]|=B(7);break;}if(m->fail==4){a[SH_IDSTS/4]=B(2);break;}if(m->fail==5)break;if(m->fail==8){a[SH_RINTSTS/4]|=B(11)|B(5);a[SH_IDSTS/4]=0xe000;break;}
        if(m->fail!=10)for(unsigned i=0;i<(m->fail==11?511u:512u);i++)m->bounce[i]=(uint8_t)(i+arg);
        m->desc.flags&=~B(31);a[SH_RINTSTS/4]|=B(3);a[SH_IDSTS/4]=m->fail==9||m->fail==10||m->fail==11?0:m->fail==12?(8u<<13):B(1);a[SH_STATUS/4]=B(2);if(m->fail==14)m->desc.buf=0x1000;if(m->fail==15)m->desc.flags|=B(31);a[SH_TCBCNT/4]=512;a[SH_TBBCNT/4]=m->fail==6?508:512;m->reads++;if(m->fail==7)res[0]=B(19);break;
    default:assert(!"unexpected command");}
    for(unsigned j=0;j<4;j++)a[(SH_RESP0+4*j)/4]=res[j];
}
static void delay(void *p,unsigned us){
    (void)us; /* Protocol delay receives sd_host*, while MMIO polling receives mock*. See separate card_delay. */
    mock *m=p;m->delays++;if(!m->pio_active||m->fail==5||m->fail==8)return;
    if(m->pio_avail<128){m->pio_avail+=16;if(m->fail==6&&m->pio_avail>=128)m->pio_avail=127;
        m->reg[SH_TCBCNT/4]=4*m->pio_avail;
        if(m->fail==3){m->reg[SH_RINTSTS/4]|=B(7);return;}
        if(m->pio_avail>=127){m->reg[SH_RINTSTS/4]|=B(3);if(m->fail==7)m->reg[SH_RESP0/4]=B(19);}
    }
}
static void card_delay(void *p,unsigned us){(void)p;(void)us;}
static void fence(void *p){(void)p;}
static sd_host host(mock *m){return(sd_host){.arg=m,.rd=rd,.wr=wr,.delay=delay,.fence=fence,.desc=&m->desc,.bounce=m->bounce,.desc_bus=0x1000,.bounce_bus=0x2000};}
static void async_tests(void){
    for(unsigned fast=0;fast<2;fast++)for(unsigned blocks=1;blocks<=32;blocks*=2){
        for(unsigned fault=0;fault<=20;fault++){
            if(blocks==1?(fault!=0&&fault!=3&&fault!=4&&fault!=5&&fault!=6&&fault!=7&&fault!=9&&fault!=12&&fault!=14&&fault!=15):(fault!=0&&fault!=16&&fault!=17&&fault!=18&&fault!=19&&fault!=20))continue;
            if(blocks<8&&fault==19)continue; /* one descriptor: last OWN never clears -> timeout */
            mock m={.v2=1};sd_host h=host(&m);h.bounce_capacity=sizeof(m.bounce);h.desc_capacity=8;
            sd_card c;uint8_t out[16384];uint32_t r[4];
            assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);assert(sd_width4(&c,sh_width)==SD_OK);
            unsigned delays=m.delays,commands=m.cmds;uint32_t t=UINT32_MAX-50u;
            memset(out,0x5a,sizeof out);m.fail=fault;h.async.fast=fast;
            assert(sh_async_begin(&h,&c,c.sectors,blocks,t)==SD_RANGE&&m.cmds==commands);
            assert(sh_async_begin(&h,&c,17,blocks,t)==SD_OK&&m.cmds==commands);
            assert(sh_async_begin(&h,&c,18,blocks,t)==SD_HOST);
            assert(sh_command(&h,13,c.rca,SD_R1,r,0)==SD_HOST&&!sh_clock(&h,4)&&!sh_stop(&h)&&!sh_reset(&h)&&!sh_width(&h,4));
            assert(sh_async_finish(&h,out,sizeof out)==SD_HOST);
            sh_async_status st=SH_ASYNC_PENDING;unsigned polls=0;
            while(st==SH_ASYNC_PENDING&&polls++<100){
                st=sh_async_poll(&h,t);t+=10000u;
                assert(m.delays==delays);for(unsigned j=0;j<sizeof out;j++)assert(out[j]==0x5a);
            }
            if(!fault||fault==9){
                assert(st==SH_ASYNC_DONE&&c.ready);
                assert(sh_async_finish(&h,out,blocks*512u-1)==SD_RANGE);
                assert(sh_async_finish(&h,out,sizeof out)==SD_OK);
                for(unsigned j=0;j<blocks*512u;j++)assert(out[j]==(uint8_t)(j+17+(blocks==1?0:j/512)));
                assert(m.cmds==commands+(blocks==1?1u:2u));
                if(!fault)assert(polls==(fast?1u:blocks==1u?7u:9u));
            }else{
                assert(st==SH_ASYNC_FAILED&&!c.ready);
                assert(sh_async_finish(&h,out,sizeof out)!=SD_OK);
                for(unsigned j=0;j<sizeof out;j++)assert(out[j]==0x5a);
                assert(sh_async_begin(&h,&c,17,1,t)==SD_HOST);
                assert(sh_command(&h,13,c.rca,SD_R1,r,0)==SD_HOST);
                assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);
            }
            assert(sh_async_poll(&h,t)==SH_ASYNC_IDLE);
        }
    }
    /* The simulated hardware completes later, while owner can do other work.
     * CMD17 runs in SDSC byte-addressing mode, with wrap in the time source. */
    for(unsigned fast=0;fast<2;fast++){
        mock m={.v2=0,.fail=5};sd_host h=host(&m);sd_card c;uint8_t out[512];
        assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);
        unsigned delays=m.delays;uint32_t t=UINT32_MAX-3u;
        h.async.fast=fast;assert(sh_async_begin(&h,&c,17,1,t)==SD_OK);
        for(unsigned j=0;j<(fast?1u:4u);j++)assert(sh_async_poll(&h,t++)==SH_ASYNC_PENDING);
        assert(m.last_arg==17*512u);
        for(unsigned j=0;j<200;j++)assert(sh_async_poll(&h,t+=50)==SH_ASYNC_PENDING);
        assert(m.delays==delays); /* 200 external scheduling opportunities */
        for(unsigned j=0;j<512;j++)m.bounce[j]=(uint8_t)(j+17*512u);
        m.desc.flags&=~B(31);m.reg[SH_RINTSTS/4]=B(2)|B(3);m.reg[SH_IDSTS/4]=B(1);
        m.reg[SH_STATUS/4]=B(2);m.reg[SH_TCBCNT/4]=512;m.reg[SH_TBBCNT/4]=512;
        sh_async_status st=SH_ASYNC_PENDING;
        for(unsigned j=0;j<10&&st==SH_ASYNC_PENDING;j++)st=sh_async_poll(&h,t++);
        assert(st==SH_ASYNC_DONE&&sh_async_finish(&h,out,sizeof out)==SD_OK);
        for(unsigned j=0;j<512;j++)assert(out[j]==(uint8_t)(j+17*512u));
    }
    /* Fast word path must retain byte fallback for deliberately unaligned
     * destinations, and complementary poison before a delayed transfer. */
    {
        mock m={.v2=1,.fail=5};sd_host h=host(&m);sd_card c;
        _Alignas(4) uint8_t out[514];memset(out,0x37,sizeof out);
        assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);
        h.async.fast=true;assert(sh_async_begin(&h,&c,17,1,0)==SD_OK);
        assert(sh_async_poll(&h,0)==SH_ASYNC_PENDING);
        for(unsigned i=0;i<512;i++)assert(m.bounce[i]==0xa5u);
        for(unsigned i=0;i<512;i++)m.bounce[i]=(uint8_t)(i+17u);
        m.desc.flags&=~B(31);m.reg[SH_RINTSTS/4]=B(2)|B(3);m.reg[SH_IDSTS/4]=B(1);
        m.reg[SH_STATUS/4]=B(2);m.reg[SH_TCBCNT/4]=512;m.reg[SH_TBBCNT/4]=512;
        assert(sh_async_poll(&h,1000)==SH_ASYNC_DONE&&sh_async_finish(&h,out+1,512)==SD_OK);
        assert(out[0]==0x37&&out[513]==0x37);
        for(unsigned i=0;i<512;i++)assert(out[i+1]==(uint8_t)(i+17u));
        puts("PASS fast delayed transfer, complementary poison and unaligned output guards");
    }
    /* Cancel at every stage, including uncollected successful result. */
    for(unsigned fast=0;fast<2;fast++)for(unsigned steps=0;steps<=9;steps++){
        mock m={.v2=1};sd_host h=host(&m);h.bounce_capacity=sizeof(m.bounce);h.desc_capacity=8;sd_card c;uint8_t out[2048];
        assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);
        memset(out,0x5a,sizeof out);h.async.fast=fast;assert(sh_async_begin(&h,&c,0,4,0)==SD_OK);
        for(unsigned j=0;j<steps;j++)sh_async_poll(&h,j);
        sh_async_cancel(&h,steps);sh_async_status st=SH_ASYNC_PENDING;
        for(unsigned j=0;j<20&&st==SH_ASYNC_PENDING;j++)st=sh_async_poll(&h,steps+j);
        assert(st==SH_ASYNC_FAILED&&!c.ready&&sh_async_finish(&h,out,sizeof out)!=SD_OK);
        for(unsigned j=0;j<sizeof out;j++)assert(out[j]==0x5a);
    }
    /* Nonblocking wait with stuck reset, timeout and no unsafe publication. */
    for(unsigned fast=0;fast<2;fast++)for(unsigned fault=0;fault<2;fault++){
        mock m={.v2=1};sd_host h=host(&m);h.bounce_capacity=sizeof(m.bounce);h.desc_capacity=8;sd_card c;uint8_t out[2048];
        assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);
        h.async.fast=fast;m.stuck_reset=fault==0;m.bad_status=fault==1;memset(out,0x5a,sizeof out);
        assert(sh_async_begin(&h,&c,0,4,0)==SD_OK);sh_async_status st=SH_ASYNC_PENDING;
        for(unsigned j=0;j<100&&st==SH_ASYNC_PENDING;j++)st=sh_async_poll(&h,j*10000u);
        assert(st==SH_ASYNC_FAILED&&!c.ready&&sh_async_finish(&h,out,sizeof out)!=SD_OK);
        for(unsigned j=0;j<sizeof out;j++)assert(out[j]==0x5a);
    }
    puts("PASS ready-register mock: single-block poll calls 7 -> 1; multi-block 9 -> 1 (not target timing)");
    puts("PASS legacy and bounded fast split-phase 1/2/4/8/16/32-block IDMAC, wrap-safe deadlines, exclusion, cancellation, faulted card, CMD13 and no delay/publication on failure");
}
int main(void){
    async_tests();
    uint32_t r[4]={0};uint64_t sectors=0;setbits(r,126,2,1);setbits(r,48,22,0x3fffff);assert(sd_decode_csd(r,&sectors)==SD_OK&&sectors==(UINT64_C(1)<<32));r[3]|=B(31);assert(sd_decode_csd(r,&sectors)==SD_CAPACITY);assert(sd_crc32((const uint8_t *)"123456789",9)==0xcbf43926u);
    for(unsigned v2=0;v2<2;v2++){
        mock m={.v2=v2};sd_host h=host(&m);sd_card c;uint8_t a[512],b[512];assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);assert(c.high_capacity==(bool)v2&&c.sectors==(v2?512000000u:524288u));assert(m.reg[SH_CLKDIV/4]==4);
        uint64_t lba=c.sectors-1;assert(sd_read(&c,lba,a)==SD_OK);assert(m.last_arg==(v2?lba:lba*512));assert(sd_read(&c,lba,b)==SD_OK);assert(!memcmp(a,b,512));unsigned n=m.cmds;assert(sd_read(&c,c.sectors,b)==SD_RANGE&&m.cmds==n);assert(sh_command(&h,24,0,SD_R1,r,a)==SD_HOST&&m.cmds==n);assert(sh_stop(&h));assert(m.reg[SH_CLKENA/4]==0);
    }
    for(unsigned fault=2;fault<=8;fault++){
        mock m={.v2=1,.fail=fault};sd_host h=host(&m);sd_card c;uint8_t a[512];memset(a,0x55,512);assert(sh_reset(&h));sd_result e=sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay});if(fault==2){assert(e==SD_TIMEOUT&&m.acmd==120);continue;}assert(e==SD_OK);e=sd_read(&c,0,a);assert(e!=SD_OK&&!c.ready);for(unsigned j=0;j<512;j++)assert(a[j]==0x55);assert(sh_stop(&h));
    }
    for(unsigned fault=0;fault<=8;fault++){
        if(fault==1||fault==2||fault==4)continue;
        mock m={.v2=1,.fail=fault};sd_host h=host(&m);h.pio=true;sd_card c;uint8_t a[512];memset(a,0x55,512);
        assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);
        sd_result e=sd_read(&c,17,a);
        if(!fault){assert(e==SD_OK&&h.pio_words==128&&h.card_bytes==512&&h.host_bytes==512);for(unsigned j=0;j<512;j++)assert(a[j]==(uint8_t)(j+17));}
        else{assert(e!=SD_OK&&!c.ready);for(unsigned j=0;j<512;j++)assert(a[j]==0x55);}
        assert(sh_stop(&h));
    }
    /* S31 observed completion without RI, stale and partial payloads despite
     * apparently valid hardware status, and unsafe completion states. */
    for(unsigned fault=9;fault<=15;fault++){
        if(fault==13)continue;
        mock m={.v2=1,.fail=fault};sd_host h=host(&m);sd_card c;uint8_t a[512],b[512];unsigned reads=99;
        assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);
        sd_result e=sd_read_pair(&c,17,a,b,&reads);
        if(fault==9){assert(e==SD_OK&&reads==2&&h.poll_reads==2&&h.ri_reads==0);for(unsigned j=0;j<512;j++)assert(a[j]==(uint8_t)(j+17));}
        else if(fault==10||fault==11){assert(e==SD_MISMATCH&&reads==2&&!c.ready&&h.poll_reads==2);}
        else{assert(e!=SD_OK&&reads==0&&!c.ready);}
        assert(sh_stop(&h));
    }
    {mock m={.v2=1,.fail=13};sd_host h=host(&m);h.pio=true;sd_card c;uint8_t a[512];memset(a,0x55,512);
     assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);
     assert(sd_read(&c,0,a)==SD_DATA&&h.pio_words==0&&h.pio_before==128&&h.pio_after==128);
     for(unsigned j=0;j<512;j++){assert(a[j]==0x55);}assert(sh_stop(&h));}
    for(unsigned fail=0;fail<=18;fail++){
        if(fail&&fail<16)continue;
        mock m={.v2=1};sd_host h=host(&m);h.bounce_capacity=sizeof(m.bounce);sd_card c;uint8_t out[2048];
        assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);
        assert(sh_command(&h,6,2,SD_R1,r,0)==SD_HOST);assert(sd_width4(&c,sh_width)==SD_OK&&m.reg[SH_CTYPE/4]==1);
        assert(sd_read_multi(&c,sh_multi,c.sectors-2,4,out)==SD_RANGE);m.fail=fail;memset(out,0xa5,sizeof(out));
        sd_result e=sd_read_multi(&c,sh_multi,17,4,out);
        if(!fail){assert(e==SD_OK&&c.ready&&h.card_bytes==2048&&h.host_bytes==2048&&h.ri_reads==1);for(unsigned i=0;i<2048;i++)assert(out[i]==(uint8_t)(i+17+i/512));}
        else{assert(e!=SD_OK&&!c.ready);for(unsigned i=0;i<2048;i++)assert(out[i]==0xa5);}
        assert(sh_stop(&h));
    }
    for(unsigned fail=0;fail<=20;fail++){
        if(fail&&fail<19)continue;
        mock m={.v2=1};sd_host h=host(&m);h.desc_capacity=8;h.bounce_capacity=sizeof(m.bounce);sd_card c;uint8_t out[16384];
        assert(sh_reset(&h));assert(sd_init(&c,(sd_bus){&h,sh_command,sh_clock,card_delay})==SD_OK);assert(sd_width4(&c,sh_width)==SD_OK);
        assert(sh_clock(&h,2));assert(m.reg[SH_CLKDIV/4]==2);assert(sd_read_multi(&c,sh_multi,c.sectors-31,32,out)==SD_RANGE);
        m.fail=fail;for(unsigned i=0;i<sizeof(out);i++)out[i]=0xa5;
        sd_result e=sd_read_multi(&c,sh_multi,17,32,out);
        if(!fail){assert(!e&&h.desc_used==8&&h.card_bytes==16384);for(unsigned i=0;i<sizeof(out);i++)assert(out[i]==(uint8_t)(i+17+i/512));}
        else{assert(e==SD_DATA&&!c.ready);for(unsigned i=0;i<sizeof(out);i++)assert(out[i]==0xa5);}
        assert(sh_stop(&h));
    }
    puts("PASS 16 KiB 8-descriptor chain, incomplete ownership and corrupted link payload rejected");
    assert(~sd_crc32_update(sd_crc32_update(~0u,(const uint8_t *)"1234",4),(const uint8_t *)"56789",5)==0xcbf43926u);
    puts("PASS 4-bit ACMD6, CMD18 4 sectors, missing auto-stop/CRC/short DMA fault injection, incremental CRC");
    uint8_t boot[512]={0};assert(!strcmp(sd_boot_hint(boot),"NO_SIGNATURE"));boot[510]=0x55;boot[511]=0xaa;memcpy(boot+3,"EXFAT   ",8);assert(!strcmp(sd_boot_hint(boot),"EXFAT_OEM"));memset(boot+3,0,8);memcpy(boot+82,"FAT32   ",8);assert(!strcmp(sd_boot_hint(boot),"FAT32_LABEL"));
    puts("PASS SDHOST mock SDSC/SDXC, chained IDMAC reset, PIO post-DTO confirmed pops, stuck FIFO, RI and idle completion, poison mismatch, CRC, short reads, timeout and untouched error buffer");
}
