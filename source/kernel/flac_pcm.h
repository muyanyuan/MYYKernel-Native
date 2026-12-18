#ifndef MYY_FLAC_PCM_H
#define MYY_FLAC_PCM_H
#include "wav_pcm.h"
#define FLAC_BLOCK_MAX 16384u
#define FLAC_INPUT_BYTES 4096u
/* One owner, no heap, native FLAC only. Frame data remains private until CRC16 passes. */
typedef struct {
    wav_read_at read; void *ctx; uint64_t size,pos,decoded,index,seektable; unsigned seekpoints;
    unsigned frame_bytes, max_frame_bytes, frame_limit;
    wav_info info; unsigned max_block, min_block, fixed_block, strategy, used, avail, bits, byte, frame_count;
    unsigned crc8,crc16; bool header,bad,io;
    bool retain_verified_tail; unsigned error_stage; uint64_t trailing_bytes;
    uint16_t table[256]; uint8_t input[FLAC_INPUT_BYTES];
    int32_t *sample[2];
    int64_t *wide_side; /* explicit 32-bit opt-in, caller-owned scratch */
    uint8_t md5[16]; bool md5_present;
} flac_decoder;
wav_result flac_open(flac_decoder *,wav_read_at,void *,uint64_t,int32_t [2][FLAC_BLOCK_MAX],wav_info *);
/* Experimental full-width decoder. Caller provides two non-overlapping PCM
 * planes and one int64 side plane, each of capacity >= STREAMINFO max_block.
 * Ordinary flac_open deliberately keeps the existing 16/24-bit policy. */
wav_result flac_open_wide(flac_decoder *,wav_read_at,void *,uint64_t,int32_t *,int32_t *,int64_t *,unsigned,wav_info *);
bool flac_wide_selftest(flac_decoder *);
/* Returns a verified frame in sample[][], n=0 only at verified logical EOF. */
wav_result flac_frame(flac_decoder *,unsigned *n);
/* Before first frame only. Use separate planes of at least max_block samples. */
/* Move to a verified seektable frame at or before target. WAV_RANGE = no usable point, decoder untouched. */
wav_result flac_seek_point(flac_decoder *,uint64_t target,unsigned *n);
/* Bounded byte probes for files without a seektable. Header CRC8 plus full frame CRC16. */
wav_result flac_seek_probe(flac_decoder *,uint64_t target,unsigned *n,uint8_t *window,unsigned cap);
wav_result flac_seek_probe_after(flac_decoder *,uint64_t target,unsigned *n,uint8_t *window,unsigned cap);
/* Resumable frame transaction. Caller owns state and private planes; no PCM
 * may be consumed until done=true and the return value is WAV_OK. Zero-init
 * before starting. To cancel, restore the original decoder descriptor. */
typedef struct {
    unsigned stage,count,strategy,ch,channel,i,width,wasted,type,order;
    unsigned parts,step,part,end,rb,k,raw_width;
    int shift; int32_t constant,coef[32]; bool narrow,final;
    int64_t wide_constant; /* only used by explicit wide decoder */
} flac_slice;
wav_result flac_frame_step(flac_decoder *,flac_slice *,unsigned budget,unsigned *n,bool *done);
bool flac_set_planes(flac_decoder *,int32_t *,int32_t *,unsigned capacity);
#endif
