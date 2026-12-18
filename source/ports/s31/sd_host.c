#include "sd_host.h"
#define BIT(n) (1u<<(n))
#define RD(reg) h->rd(h->arg,(reg))
#define WR(reg,v) h->wr(h->arg,(reg),(v))
#define DELAY() h->delay(h->arg,10)
#define FENCE() h->fence(h->arg)
#define RAW_ERR (BIT(1)|BIT(6)|BIT(7)|BIT(8)|BIT(9)|BIT(10)|BIT(11)|BIT(12)|BIT(13)|BIT(15))
#define DMA_ERR (BIT(2)|BIT(4)|BIT(5)|BIT(9))
#define DMA_EVENTS (BIT(1)|BIT(2)|BIT(4)|BIT(5)|BIT(8)|BIT(9))
#define FIFO_COUNT(s) (((s)>>17)&0x1fffu)
/* Small 4-byte DMA burst, RX request at four FIFO locations; conservative while qualifying. */
#define FIFO_THRESH ((1u<<28)|(3u<<16)|4u)
#define SEG_BYTES 2048u
#define DMA_SELECT (BIT(25)|BIT(5))
/* Nonzero state owns the controller, including uncollected results. */
static bool async_owned(const sd_host *h){return h->async.state!=0;}
static bool clear_wait(sd_host *h,unsigned reg,uint32_t bits){for(unsigned i=0;i<10000;i++){if(!(RD(reg)&bits))return true;DELAY();}return false;}
static void snap(sd_host *h){h->raw=RD(SH_RINTSTS);h->idsts=RD(SH_IDSTS);h->status=RD(SH_STATUS);}
static void transfer_snap(sd_host *h){
    snap(h);FENCE();h->ctrl=RD(SH_CTRL);h->bmod=RD(SH_BMOD);h->dbaddr=RD(SH_DBADDR);
    h->dscaddr=RD(SH_DSCADDR);h->bufaddr=RD(SH_BUFADDR);h->desc_flags=h->desc->flags;
    h->card_bytes=RD(SH_TCBCNT);h->host_bytes=RD(SH_TBBCNT);h->fifoth=RD(SH_FIFOTH);
    h->idinten=RD(SH_IDINTEN);h->intmask=RD(SH_INTMASK);
    h->desc_size=h->desc->size;h->desc_buf=h->desc->buf;h->desc_next=h->desc->next;
}
bool sh_reset(sd_host *h){
    if(!h||async_owned(h)||!h->rd||!h->wr||!h->delay||!h->fence||!h->desc||!h->bounce||!h->desc_bus||!h->bounce_bus||(h->desc_bus&3)||(h->bounce_bus&3))return false;
    h->app_pending=false;h->phase=1;WR(SH_INTMASK,0);WR(SH_IDINTEN,0);WR(SH_CTRL,7);if(!clear_wait(h,SH_CTRL,7)){snap(h);return false;}
    WR(SH_BMOD,1);if(!clear_wait(h,SH_BMOD,1)){snap(h);return false;}
    WR(SH_RINTSTS,0xffffffffu);WR(SH_IDSTS,0xffffffffu);WR(SH_TMOUT,0xffffffffu);WR(SH_CTYPE,0);WR(SH_FIFOTH,FIFO_THRESH);h->async.faulted=false;return true;
}
static bool update(sd_host *h){if(!clear_wait(h,SH_CMD,BIT(31)))return false;WR(SH_RINTSTS,0xffffffffu);WR(SH_CMDARG,0);WR(SH_CMD,BIT(31)|BIT(21)|BIT(13)|BIT(29));bool ok=clear_wait(h,SH_CMD,BIT(31));snap(h);return ok&&!(h->raw&BIT(12));}
bool sh_clock(void *p,unsigned div){sd_host *h=p;if(async_owned(h)||h->async.faulted)return false;h->phase=2;if(!div||div>255)return false;WR(SH_CLKENA,0);if(!update(h))return false;WR(SH_CLKSRC,0);WR(SH_CLKDIV,div);if(!update(h))return false;WR(SH_CLKENA,1);return update(h);}
static bool stop_dma(sd_host *h){
    WR(SH_INTMASK,0);WR(SH_IDINTEN,0);WR(SH_CTRL,0);WR(SH_BMOD,0);FENCE();
    WR(SH_CTRL,6);bool a=clear_wait(h,SH_CTRL,6);
    WR(SH_BMOD,1);bool b=clear_wait(h,SH_BMOD,1);FENCE();return a&&b;
}
bool sh_stop(sd_host *h){if(async_owned(h))return false;bool a=stop_dma(h);WR(SH_CLKENA,0);bool b=update(h);WR(SH_INTMASK,0);WR(SH_IDINTEN,0);return a&&b;}
static bool allowed(unsigned i,sd_resp t,bool data){switch(i){case 0:return t==SD_R0&&!data;case 2:case 9:return t==SD_R2&&!data;case 3:return t==SD_R6&&!data;case 8:return t==SD_R7&&!data;case 41:return t==SD_R3&&!data;case 6:case 7:case 13:case 16:case 55:return t==SD_R1&&!data;case 17:case 18:return t==SD_R1&&data;default:return false;}}
static sd_result command_n(void *p,unsigned i,uint32_t arg,sd_resp type,uint32_t r[4],uint8_t *out,unsigned bytes){
    sd_host *h=p;if(async_owned(h)||h->async.faulted)return SD_HOST;if(!allowed(i,type,out!=0)|| (i==6&&(!h->app_pending||(arg!=0&&arg!=2))) || (i==18&&(h->pio||bytes<1024||bytes>SD_MAX_BLOCKS*512u||bytes%512)) || (out&&bytes>(h->bounce_capacity?h->bounce_capacity:512)))return SD_HOST;
    unsigned segments=out?(bytes+SEG_BYTES-1)/SEG_BYTES:0;
    if(segments>(h->desc_capacity?h->desc_capacity:1u)||
       (segments&&(h->desc_bus>UINT32_MAX-(segments-1)*sizeof(sd_idmac_desc)||h->bounce_bus>UINT32_MAX-(bytes-1))))return SD_RANGE;
    if(out)h->desc_used=segments;
    h->app_pending=false;h->phase=3;h->pio_words=0;h->completion=0;h->pio_before=0;h->pio_after=0;
    if(!clear_wait(h,SH_CMD,BIT(31))){snap(h);return SD_TIMEOUT;}
    /* CMD13 may query a busy card. Do not wait for DAT0 on CMD0 or CMD13. */
    if(i!=0&&i!=13&&!clear_wait(h,SH_STATUS,BIT(9))){snap(h);return SD_TIMEOUT;}
    WR(SH_RINTSTS,0xffffffffu);WR(SH_IDSTS,0xffffffffu);
    if(out){
        h->phase=4;if(!stop_dma(h)){transfer_snap(h);return SD_HOST;}
        WR(SH_RINTSTS,0xffffffffu);WR(SH_IDSTS,0xffffffffu);
        WR(SH_FIFOTH,FIFO_THRESH);WR(SH_BLKSIZ,512);WR(SH_BYTCNT,bytes);
        /* Consecutive reads use complementary prefill. Pair qualification rejects
         * stale or partly unchanged DMA buffers even for all-zero sectors. */
        h->poison=(++h->read_seq&1u)?0xa5u:0x5au;
        for(unsigned j=0;j<bytes;j++)h->bounce[j]=(uint8_t)h->poison;
        for(unsigned k=0;k<segments;k++){
            unsigned off=k*SEG_BYTES,len=bytes-off>SEG_BYTES?SEG_BYTES:bytes-off;
            h->desc[k]=(sd_idmac_desc){0,len,h->bounce_bus+off,k+1<segments?h->desc_bus+(k+1)*sizeof(sd_idmac_desc):0};
        }
        if(!h->pio){
            /* Match linked-list format and reset ordering of the vendor engine.
             * Publish OWN last; SWR clears DBADDR, so program it afterwards. */
            /* Last-to-first publication, before enabling the engine. DIC on
             * intermediate segments, RI from final descriptor only. */
            FENCE();for(unsigned k=segments;k>0;k--){unsigned d=k-1;
                h->desc[d].flags=BIT(31)|BIT(4)|(d==0?BIT(3):0)|(d+1==segments?BIT(2):BIT(1));
            }FENCE();
            WR(SH_CTRL,DMA_SELECT);WR(SH_BMOD,1);
            if(!clear_wait(h,SH_BMOD,1)){transfer_snap(h);stop_dma(h);return SD_HOST;}
            WR(SH_IDSTS,0xffffffffu);WR(SH_DBADDR,h->desc_bus);
            /* Enable status production, not CPU IRQ delivery (CTRL.INT_ENABLE=0). */
            WR(SH_IDINTEN,DMA_EVENTS);
            WR(SH_BMOD,BIT(7)|BIT(1));FENCE();WR(SH_PLDMND,1);
            if((RD(SH_CTRL)&DMA_SELECT)!=DMA_SELECT||!(RD(SH_BMOD)&BIT(7))||RD(SH_DBADDR)!=h->desc_bus||(RD(SH_IDINTEN)&DMA_EVENTS)!=DMA_EVENTS){transfer_snap(h);stop_dma(h);return SD_HOST;}
        }else{
            /* PIO diagnostic: request RXDR status, global IRQ still disabled. */
            WR(SH_INTMASK,BIT(5)|BIT(3)|BIT(2));
        }
        FENCE();
    }
    uint32_t w=BIT(31)|BIT(29)|i;
    if(i!=0&&i!=13)w|=BIT(13);
    if(i==0)w|=BIT(15);
    if(type!=SD_R0)w|=BIT(6);
    if(type==SD_R2)w|=BIT(7);
    if(type!=SD_R0&&type!=SD_R3)w|=BIT(8);
    if(out)w|=BIT(9);
    if(i==18)w|=BIT(12); /* automatic CMD12; require ACD below */
    h->phase=5;h->cmdword=w;WR(SH_CMDARG,arg);WR(SH_CMD,w);
    sd_result result=SD_TIMEOUT;
    for(unsigned j=0;j<(out?50000u:10000u);j++){
        snap(h);uint32_t err=h->raw&RAW_ERR;
        if(type==SD_R3)err&=~BIT(6);
        if(err){result=(err&(BIT(8)|BIT(9)|BIT(10)))?SD_TIMEOUT:SD_HOST;break;}
        if(out&&!h->pio&&(h->idsts&DMA_ERR)){result=SD_DATA;break;}
        if(out&&h->pio){
            /* The real S31 returned DTO with all 128 words in FIFO, but fast
             * reads did not pop it. Diagnose a single-sector, post-DTO drain.
             * Do not count any word until the stable FIFO count decreases. */
            if((h->raw&(BIT(2)|BIT(3)))==(BIT(2)|BIT(3))){
                if(RD(SH_TCBCNT)!=512){result=SD_DATA;break;}
                h->pio_before=FIFO_COUNT(RD(SH_STATUS));h->pio_after=h->pio_before;
                if(h->pio_before!=128){result=SD_DATA;break;}
                result=SD_OK;
                while(h->pio_words<128){
                    unsigned before=FIFO_COUNT(RD(SH_STATUS));
                    if(before!=128-h->pio_words){result=SD_DATA;break;}
                    FENCE();uint32_t v=RD(SH_FIFO);FENCE();
                    unsigned after=before;
                    for(unsigned k=0;k<100;k++){
                        after=FIFO_COUNT(RD(SH_STATUS));
                        if(after!=before)break;
                        h->delay(h->arg,1);
                    }
                    h->pio_after=after;
                    if(after+1!=before){result=SD_DATA;break;}
                    unsigned off=h->pio_words++*4;
                    for(unsigned k=0;k<4;k++)h->bounce[off+k]=(uint8_t)(v>>(8*k));
                }
                snap(h);
                if(h->raw&RAW_ERR)result=SD_HOST;
                if(result==SD_OK){
                    if(h->pio_words==128&&(h->status&BIT(2))&&FIFO_COUNT(h->status)==0&&RD(SH_TCBCNT)==512&&RD(SH_TBBCNT)==512)h->completion=3;
                    else result=SD_DATA;
                }
                break;
            }
        }else if(h->raw&BIT(2)){
            if(!out){result=SD_OK;break;}
            FENCE();
            if((h->raw&BIT(3))&&(i!=18||(h->raw&BIT(14)))&&!(h->desc[segments-1].flags&BIT(31))){
                /* S31 can close the descriptor with no RI when status is masked.
                 * A polling completion is allowed only for a fully idle engine,
                 * drained FIFO, exact counts, intact descriptor and no errors.
                 * Caller must qualify the media with complementary repeat reads. */
                bool intact=true;
                for(unsigned k=0;k<segments;k++){
                    unsigned off=k*SEG_BYTES,len=bytes-off>SEG_BYTES?SEG_BYTES:bytes-off;
                    uint32_t flags=BIT(4)|(k==0?BIT(3):0)|(k+1==segments?BIT(2):BIT(1));
                    if(h->desc[k].flags!=flags||h->desc[k].size!=len||h->desc[k].buf!=h->bounce_bus+off||h->desc[k].next!=(k+1<segments?h->desc_bus+(k+1)*sizeof(sd_idmac_desc):0))intact=false;
                }
                if(!intact){result=SD_DATA;break;}
                if((h->idsts&(15u<<13))==0&&!(h->status&(BIT(9)|BIT(10)))&&(h->status&BIT(2))&&FIFO_COUNT(h->status)==0){
                    if(RD(SH_TCBCNT)==bytes&&RD(SH_TBBCNT)==bytes){result=SD_OK;h->completion=(h->idsts&BIT(1))?1:2;}
                    else result=SD_DATA;
                    break;
                }
            }
        }
        DELAY();
    }
    h->phase=6;
    for(unsigned j=0;j<4;j++)r[j]=RD(SH_RESP0+4*j);
    if(result==SD_OK&&type==SD_R1&&(r[0]&0xfdffe008u))result=SD_RESPONSE;
    if(out){transfer_snap(h);if(h->raw&RAW_ERR)result=SD_HOST;if(!h->pio&&(h->idsts&DMA_ERR))result=SD_DATA;if(!stop_dma(h))result=SD_HOST;if(result==SD_OK){FENCE();for(unsigned j=0;j<bytes;j++)out[j]=h->bounce[j];if(h->completion==1)h->ri_reads++;else if(h->completion==2)h->poll_reads++;else if(h->completion==3)h->pio_reads++;}}
    if(result==SD_OK&&i==55&&(r[0]&32))h->app_pending=true;
    WR(SH_RINTSTS,0xffffffffu);WR(SH_IDSTS,0xffffffffu);return result;
}

bool sh_width(void *p,unsigned width){sd_host *h=p;if(async_owned(h)||h->async.faulted)return false;if(width!=1&&width!=4)return false;if(!clear_wait(h,SH_CMD,BIT(31))||!clear_wait(h,SH_STATUS,BIT(9)))return false;WR(SH_CTYPE,width==4?1u:0u);FENCE();return RD(SH_CTYPE)==(width==4?1u:0u);}
sd_result sh_command(void *p,unsigned i,uint32_t arg,sd_resp t,uint32_t r[4],uint8_t *out){if(i==18)return SD_HOST;return command_n(p,i,arg,t,r,out,out?512:0);}
sd_result sh_multi(void *p,uint32_t arg,unsigned blocks,uint32_t r[4],uint8_t *out){if(!out||blocks<2||blocks>SD_MAX_BLOCKS)return SD_RANGE;return command_n(p,18,arg,SD_R1,r,out,blocks*512);}

/* Split-phase IDMAC read. Keep the existing synchronous/PIO engine unchanged.
 * Reset ordering, descriptor layout, status acceptance and exact counts mirror
 * command_n. A failed request invalidates the card; reidentify before reuse. */
enum { A_IDLE, A_READY, A_RESET_CTRL, A_RESET_DMA, A_ARM_RESET,
       A_TRANSFER, A_STOP_CTRL, A_STOP_DMA, A_STATUS_READY, A_STATUS,
       A_DONE, A_FAILED };
#define A_SHORT_US 100000u
#define A_DATA_US 500000u
static void a_state(sd_host *h,unsigned state,uint32_t now){
    h->async.state=state;h->async.started=now;
}
static bool a_expired(sd_host *h,uint32_t now,unsigned limit){
    return (uint32_t)(now-h->async.started)>=limit;
}
static void a_fail(sd_host *h,sd_result e){
    h->async.result=e;h->async.card->ready=false;
    h->async.faulted=true;h->async.state=A_FAILED;
}
static void a_stop(sd_host *h,sd_result e,uint32_t now){
    h->async.result=e;
    if(e)h->async.card->ready=false;
    WR(SH_INTMASK,0);WR(SH_IDINTEN,0);WR(SH_CTRL,0);WR(SH_BMOD,0);FENCE();
    WR(SH_CTRL,6);a_state(h,A_STOP_CTRL,now);
}
static void a_done(sd_host *h){
    WR(SH_RINTSTS,0xffffffffu);WR(SH_IDSTS,0xffffffffu);
    h->async.state=A_DONE;
}
sd_result sh_async_begin(sd_host *h,sd_card *c,uint64_t lba,unsigned blocks,uint32_t now){
    if(!h||!c||c->bus.ctx!=h||async_owned(h)||h->async.faulted||h->pio||!h->rd||!h->wr||!h->fence||!h->desc||!h->bounce||!h->desc_bus||!h->bounce_bus||(h->desc_bus&3)||(h->bounce_bus&3))return SD_HOST;
    if(!c->ready||!blocks||blocks>SD_MAX_BLOCKS||lba>=c->sectors||blocks>c->sectors-lba||lba+blocks-1>UINT32_MAX||(!c->high_capacity&&lba+blocks-1>UINT32_MAX/512u))return SD_RANGE;
    unsigned bytes=blocks*512u,segments=(bytes+SEG_BYTES-1)/SEG_BYTES;
    if(bytes>(h->bounce_capacity?h->bounce_capacity:512u)||segments>(h->desc_capacity?h->desc_capacity:1u)||h->desc_bus>UINT32_MAX-(segments-1)*sizeof(sd_idmac_desc)||h->bounce_bus>UINT32_MAX-(bytes-1))return SD_RANGE;
    h->async.card=c;h->async.arg=(uint32_t)(c->high_capacity?lba:lba*512u);
    h->async.bytes=bytes;h->async.segments=segments;h->async.result=SD_OK;
    h->desc_used=segments;h->app_pending=false;h->completion=0;h->phase=3;
    a_state(h,A_READY,now);return SD_OK;
}
/* Volatile word access to the DMA byte-backed bounce. The physical and
 * virtual buffers must both be aligned; preserve byte fallback otherwise.
 * Complementary poison remains mandatory, including fast mode. */
typedef uint32_t sd_alias_word __attribute__((may_alias));
static void a_poison(sd_host *h,unsigned bytes){
    unsigned j=0;
    if(h->async.fast&&!((uintptr_t)h->bounce&3u)){
        uint32_t w=(uint32_t)h->poison*UINT32_C(0x01010101);
        for(;bytes-j>=4u;j+=4u)*(volatile sd_alias_word *)(h->bounce+j)=w;
    }
    for(;j<bytes;j++)h->bounce[j]=(uint8_t)h->poison;
}
static void a_copy(sd_host *h,uint8_t *out,unsigned bytes){
    unsigned j=0;
    if(h->async.fast&&!(((uintptr_t)h->bounce|(uintptr_t)out)&3u)){
        for(;bytes-j>=4u;j+=4u)*(sd_alias_word *)(out+j)=*(volatile const sd_alias_word *)(h->bounce+j);
    }
    for(;j<bytes;j++)out[j]=h->bounce[j];
}
static sh_async_status a_poll_one(sd_host *h,uint32_t now){
    if(!h)return SH_ASYNC_FAILED;
    unsigned bytes=h->async.bytes,segments=h->async.segments;
    switch(h->async.state){
    case A_IDLE:return SH_ASYNC_IDLE;
    case A_DONE:return SH_ASYNC_DONE;
    case A_FAILED:return SH_ASYNC_FAILED;
    case A_READY:
        if((RD(SH_CMD)&BIT(31))||(RD(SH_STATUS)&BIT(9))){
            if(a_expired(h,now,A_SHORT_US)){snap(h);a_stop(h,SD_TIMEOUT,now);}
            break;
        }
        WR(SH_RINTSTS,0xffffffffu);WR(SH_IDSTS,0xffffffffu);
        WR(SH_INTMASK,0);WR(SH_IDINTEN,0);WR(SH_CTRL,0);WR(SH_BMOD,0);FENCE();
        WR(SH_CTRL,6);h->phase=4;a_state(h,A_RESET_CTRL,now);break;
    case A_RESET_CTRL:
        if(RD(SH_CTRL)&6u){if(a_expired(h,now,A_SHORT_US))a_stop(h,SD_HOST,now);break;}
        WR(SH_BMOD,1);a_state(h,A_RESET_DMA,now);break;
    case A_RESET_DMA:
        if(RD(SH_BMOD)&1u){if(a_expired(h,now,A_SHORT_US))a_stop(h,SD_HOST,now);break;}
        FENCE();WR(SH_RINTSTS,0xffffffffu);WR(SH_IDSTS,0xffffffffu);
        WR(SH_FIFOTH,FIFO_THRESH);WR(SH_BLKSIZ,512);WR(SH_BYTCNT,bytes);
        h->poison=(++h->read_seq&1u)?0xa5u:0x5au;
        a_poison(h,bytes);
        for(unsigned k=0;k<segments;k++){
            unsigned off=k*SEG_BYTES,len=bytes-off>SEG_BYTES?SEG_BYTES:bytes-off;
            h->desc[k]=(sd_idmac_desc){0,len,h->bounce_bus+off,k+1<segments?h->desc_bus+(k+1)*sizeof(sd_idmac_desc):0};
        }
        FENCE();for(unsigned k=segments;k>0;k--){unsigned d=k-1;
            h->desc[d].flags=BIT(31)|BIT(4)|(d==0?BIT(3):0)|(d+1==segments?BIT(2):BIT(1));
        }FENCE();WR(SH_CTRL,DMA_SELECT);WR(SH_BMOD,1);a_state(h,A_ARM_RESET,now);break;
    case A_ARM_RESET:
        if(RD(SH_BMOD)&1u){if(a_expired(h,now,A_SHORT_US))a_stop(h,SD_HOST,now);break;}
        WR(SH_IDSTS,0xffffffffu);WR(SH_DBADDR,h->desc_bus);WR(SH_IDINTEN,DMA_EVENTS);
        WR(SH_BMOD,BIT(7)|BIT(1));FENCE();WR(SH_PLDMND,1);
        if((RD(SH_CTRL)&DMA_SELECT)!=DMA_SELECT||!(RD(SH_BMOD)&BIT(7))||RD(SH_DBADDR)!=h->desc_bus||(RD(SH_IDINTEN)&DMA_EVENTS)!=DMA_EVENTS){transfer_snap(h);a_stop(h,SD_HOST,now);break;}
        FENCE();h->phase=5;h->async.card->last_cmd=bytes==512?17u:18u;
        h->cmdword=BIT(31)|BIT(29)|BIT(13)|BIT(6)|BIT(8)|BIT(9)|h->async.card->last_cmd|(bytes==512?0:BIT(12));
        WR(SH_CMDARG,h->async.arg);WR(SH_CMD,h->cmdword);a_state(h,A_TRANSFER,now);break;
    case A_TRANSFER:{
        snap(h);uint32_t err=h->raw&RAW_ERR;sd_result result=SD_OK;
        if(err)result=(err&(BIT(8)|BIT(9)|BIT(10)))?SD_TIMEOUT:SD_HOST;
        else if(h->idsts&DMA_ERR)result=SD_DATA;
        else if(a_expired(h,now,A_DATA_US))result=SD_TIMEOUT;
        else if((h->raw&(BIT(2)|BIT(3)))==(BIT(2)|BIT(3))&&(bytes==512||(h->raw&BIT(14)))){
            FENCE();
            if(h->desc[segments-1].flags&BIT(31))break;
            for(unsigned k=0;k<segments;k++){
                unsigned off=k*SEG_BYTES,len=bytes-off>SEG_BYTES?SEG_BYTES:bytes-off;
                uint32_t flags=BIT(4)|(k==0?BIT(3):0)|(k+1==segments?BIT(2):BIT(1));
                if(h->desc[k].flags!=flags||h->desc[k].size!=len||h->desc[k].buf!=h->bounce_bus+off||h->desc[k].next!=(k+1<segments?h->desc_bus+(k+1)*sizeof(sd_idmac_desc):0))result=SD_DATA;
            }
            if(!result){
                if((h->idsts&(15u<<13))||(h->status&(BIT(9)|BIT(10)))||!(h->status&BIT(2))||FIFO_COUNT(h->status))break;
                if(RD(SH_TCBCNT)!=bytes||RD(SH_TBBCNT)!=bytes)result=SD_DATA;
                else if(RD(SH_RESP0)&0xfdffe008u)result=SD_RESPONSE;
                else h->completion=(h->idsts&BIT(1))?1:2;
            }
        }else break;
        h->phase=6;transfer_snap(h);
        if(h->raw&RAW_ERR)result=SD_HOST;
        if(h->idsts&DMA_ERR)result=SD_DATA;
        a_stop(h,result,now);break;
    }
    case A_STOP_CTRL:
        if(RD(SH_CTRL)&6u){if(a_expired(h,now,A_SHORT_US))a_fail(h,SD_HOST);break;}
        WR(SH_BMOD,1);a_state(h,A_STOP_DMA,now);break;
    case A_STOP_DMA:
        if(RD(SH_BMOD)&1u){if(a_expired(h,now,A_SHORT_US))a_fail(h,SD_HOST);break;}
        FENCE();WR(SH_RINTSTS,0xffffffffu);WR(SH_IDSTS,0xffffffffu);
        if(h->async.result){a_fail(h,h->async.result);break;}
        if(bytes>512){a_state(h,A_STATUS_READY,now);break;}
        a_done(h);break;
    case A_STATUS_READY:
        if(RD(SH_CMD)&BIT(31)){if(a_expired(h,now,A_SHORT_US))a_fail(h,SD_TIMEOUT);break;}
        h->async.card->last_cmd=13;h->cmdword=BIT(31)|BIT(29)|BIT(6)|BIT(8)|13u;
        WR(SH_CMDARG,h->async.card->rca);WR(SH_CMD,h->cmdword);a_state(h,A_STATUS,now);break;
    case A_STATUS:
        snap(h);
        if(h->raw&RAW_ERR){a_fail(h,SD_HOST);break;}
        if(a_expired(h,now,A_SHORT_US)){a_fail(h,SD_TIMEOUT);break;}
        if(h->raw&BIT(2)){
            uint32_t r=RD(SH_RESP0);
            if((r&0xfdffe008u)||(r&0x1f00u)!=0x900u)a_fail(h,SD_RESPONSE);
            else a_done(h);
        }break;
    default:a_fail(h,SD_HOST);break;
    }
    return h->async.state==A_DONE?SH_ASYNC_DONE:h->async.state==A_FAILED?SH_ASYNC_FAILED:SH_ASYNC_PENDING;
}
/* Never spin waiting for a register. Continue only after a state transition,
 * up to the number of states in a full request. Existing timeouts, reset
 * ordering, descriptor checks, exact counters and CMD13 stay in a_poll_one. */
sh_async_status sh_async_poll(sd_host *h,uint32_t now){
    if(!h)return SH_ASYNC_FAILED;
    unsigned budget=h->async.fast?10u:1u;
    while(budget--){
        unsigned before=h->async.state;
        sh_async_status st=a_poll_one(h,now);
        if(st!=SH_ASYNC_PENDING||h->async.state==before)return st;
    }
    return SH_ASYNC_PENDING;
}
void sh_async_cancel(sd_host *h,uint32_t now){
    if(!h||!async_owned(h)||h->async.state==A_FAILED)return;
    /* Conservative cancellation: no CMD12 recovery assumed. Reinitialize card
     * before any more I/O, even if the transfer was already complete. */
    if(h->async.state==A_STOP_CTRL||h->async.state==A_STOP_DMA){h->async.result=SD_HOST;h->async.card->ready=false;return;}
    if(h->async.state==A_DONE||h->async.state==A_STATUS_READY){a_fail(h,SD_HOST);return;}
    a_stop(h,SD_HOST,now);
}
sd_result sh_async_finish(sd_host *h,uint8_t *out,unsigned capacity){
    if(!h)return SD_HOST;
    if(h->async.state!=A_DONE&&h->async.state!=A_FAILED)return SD_HOST;
    sd_result r=h->async.result;
    if(!r){
        if(!out||capacity<h->async.bytes)return SD_RANGE; /* allow retry */
        FENCE();a_copy(h,out,h->async.bytes);
        if(h->completion==1)h->ri_reads++;else if(h->completion==2)h->poll_reads++;
    }
    h->async.state=A_IDLE;h->async.card=0;return r;
}
