#ifndef MYY_WAV_PCM_H
#define MYY_WAV_PCM_H
#include <stdint.h>
#include <stdbool.h>
typedef bool (*wav_read_at)(void *,uint64_t,uint8_t *,unsigned);
typedef enum {WAV_OK,WAV_IO,WAV_FORMAT,WAV_UNSUPPORTED,WAV_RANGE} wav_result;
typedef struct {uint64_t offset,bytes,frames;uint32_t rate;unsigned channels,bits,align;bool is_float,big_endian;} wav_info;
wav_result wav_parse(wav_read_at,void *,uint64_t,wav_info *);
wav_result aiff_parse(wav_read_at,void *,uint64_t,wav_info *);
/* PCM (LE/BE/IEEE-float32), mono duplicated, 16/24/32 bit left-aligned in 32-bit slots. */
bool wav_unpack(const wav_info *,const uint8_t *,unsigned frames,uint32_t *);
#endif
