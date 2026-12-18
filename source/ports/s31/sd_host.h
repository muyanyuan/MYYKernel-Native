#ifndef MYY_SD_HOST_H
#define MYY_SD_HOST_H
#include "sd_native.h"
/* Synopsys SDHOST register offsets (S31). PIO or IDMAC, no interrupt delivery. */
enum { SH_CTRL=0x00,SH_CLKDIV=0x08,SH_CLKSRC=0x0c,SH_CLKENA=0x10,SH_TMOUT=0x14,SH_CTYPE=0x18,SH_BLKSIZ=0x1c,SH_BYTCNT=0x20,SH_INTMASK=0x24,SH_CMDARG=0x28,SH_CMD=0x2c,SH_RESP0=0x30,SH_RINTSTS=0x44,SH_STATUS=0x48,SH_FIFOTH=0x4c,SH_TCBCNT=0x5c,SH_TBBCNT=0x60,SH_VERID=0x6c,SH_HCON=0x70,SH_BMOD=0x80,SH_PLDMND=0x84,SH_DBADDR=0x88,SH_IDSTS=0x8c,SH_IDINTEN=0x90,SH_DSCADDR=0x94,SH_BUFADDR=0x98,SH_FIFO=0x200 };
typedef struct {uint32_t flags,size,buf,next;} sd_idmac_desc;
typedef struct {
    void *arg;uint32_t (*rd)(void *,unsigned);void (*wr)(void *,unsigned,uint32_t);
    void (*delay)(void *,unsigned);void (*fence)(void *);
    volatile sd_idmac_desc *desc; volatile uint8_t *bounce;
    uint32_t desc_bus,bounce_bus;uint32_t raw,idsts,status,cmdword;unsigned phase;
    unsigned bounce_capacity; /* zero = legacy 512-byte buffer */
    unsigned desc_capacity; /* zero = one descriptor; each segment <=2048 B */
    unsigned desc_used;
    bool app_pending;
    bool pio; /* selected before reset, never switch mid-command */
    uint32_t ctrl,bmod,dbaddr,dscaddr,bufaddr,desc_flags,card_bytes,host_bytes,pio_words,fifoth;
    uint32_t idinten,intmask,desc_size,desc_buf,desc_next,pio_before,pio_after,poison;
    unsigned read_seq,completion,ri_reads,poll_reads,pio_reads; /* 0 none, 1 RI, 2 idle poll, 3 PIO */
    /* Cooperative raw-read request, exclusive Core0 owner. */
    struct {
        sd_card *card;
        uint32_t arg, started;
        unsigned state, bytes, segments;
        sd_result result;
        bool faulted;
        bool fast; /* owner selects before begin; bounded ready-state advancement */
    } async;
} sd_host;
/* No delay or blocking wait in begin/poll/cancel. Caller supplies monotonic
 * uint32 microseconds (wrap permitted) and polls until terminal. No buffer
 * publication until successful finish, including CMD13 for multi-block.
 * Only one owner; never call from an IRQ or overlap filesystem requests. */
typedef enum { SH_ASYNC_IDLE, SH_ASYNC_PENDING, SH_ASYNC_DONE, SH_ASYNC_FAILED } sh_async_status;
sd_result sh_async_begin(sd_host *,sd_card *,uint64_t lba,unsigned blocks,uint32_t now_us);
sh_async_status sh_async_poll(sd_host *,uint32_t now_us);
void sh_async_cancel(sd_host *,uint32_t now_us);
sd_result sh_async_finish(sd_host *,uint8_t *out,unsigned capacity);

bool sh_reset(sd_host *h);
bool sh_clock(void *h,unsigned div);
sd_result sh_command(void *h,unsigned i,uint32_t arg,sd_resp type,uint32_t r[4],uint8_t *out);
bool sh_stop(sd_host *h);
bool sh_width(void *h,unsigned width);
sd_result sh_multi(void *h,uint32_t arg,unsigned blocks,uint32_t r[4],uint8_t *out);
#endif
