#ifndef MYY_SD_NATIVE_H
#define MYY_SD_NATIVE_H
#include <stdint.h>
#include <stdbool.h>
/* Single foreground owner. Commands and data are exclusively read-only SD memory.
 * R2 words are ordered least significant first, as in SDHOST RESP0..3. */
typedef enum { SD_OK=0, SD_TIMEOUT=1, SD_HOST=2, SD_RESPONSE=3, SD_CAPACITY=4, SD_RANGE=5, SD_DATA=6, SD_MISMATCH=7 } sd_result;
typedef enum { SD_R0, SD_R1, SD_R2, SD_R3, SD_R6, SD_R7 } sd_resp;
typedef struct {
    void *ctx;
    sd_result (*command)(void *,unsigned,uint32_t,sd_resp,uint32_t[4],uint8_t *);
    bool (*clock)(void *,unsigned divider); /* fixed host divider 8, card divider 2*n */
    void (*delay)(void *,unsigned us);
} sd_bus;
typedef struct { sd_bus bus; uint64_t sectors; uint32_t ocr,rca; uint32_t csd[4],cid[4]; unsigned last_cmd; bool high_capacity,ready; } sd_card;
sd_result sd_decode_csd(const uint32_t csd[4],uint64_t *sectors);
sd_result sd_init(sd_card *c,sd_bus bus);
sd_result sd_read(sd_card *c,uint64_t lba,uint8_t out[512]);
/* Two reads of the same LBA, full byte comparison. Caller supplies distinct scratch buffers. */
sd_result sd_read_pair(sd_card *c,uint64_t lba,uint8_t a[512],uint8_t b[512],unsigned *reads);
#define SD_MAX_BLOCKS 32u
typedef sd_result (*sd_multi_fn)(void *,uint32_t,unsigned,uint32_t[4],uint8_t *);
sd_result sd_width4(sd_card *,bool (*)(void *,unsigned));
sd_result sd_read_multi(sd_card *,sd_multi_fn,uint64_t,unsigned,uint8_t *);
uint32_t sd_crc32_update(uint32_t state,const uint8_t *data,unsigned size);
uint32_t sd_crc32(const uint8_t *data,unsigned size);
/* Hint only, not a mounted filesystem. */
const char *sd_boot_hint(const uint8_t data[512]);
#endif
