#ifndef MYY_FLAC_MD5_H
#define MYY_FLAC_MD5_H
#include <stdint.h>
#include <stdbool.h>
typedef struct {uint32_t h[4];uint64_t total;unsigned used;uint8_t buf[64];} flac_md5;
void flac_md5_init(flac_md5 *);
void flac_md5_update(flac_md5 *,const uint8_t *,unsigned);
void flac_md5_final(flac_md5 *,uint8_t [16]);
#endif
