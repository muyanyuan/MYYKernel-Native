#ifndef MYY_MP3_DECODER_H
#define MYY_MP3_DECODER_H
#include "mp3_stream.h"
/* Single owner, Core0 foreground only; pointer valid until next decode. */
void mp3_decoder_reset(void);
#if MYY_MP3_NEXT_PRIME
/* Core0 only. Independent decoder, exact compressed-frame match on adoption. */
#define MYY_MP3_PRIME_MAX 4u
unsigned mp3_decoder_prime_count(void);
bool mp3_decoder_prime(const uint8_t *,const mp3_header *);
void mp3_decoder_prime_clear(void);
unsigned mp3_decoder_prime_hits(void);
/* Copy compressed prefix for a cache-only verification transaction. */
bool mp3_decoder_prime_snapshot(unsigned,uint8_t *,mp3_header *);
/* Read-only view; valid until prime slots change. Never changes live decoder. */
const float *mp3_decoder_prime_peek(const uint8_t *,const mp3_header *);
const float *mp3_decoder_prime_peek_at(unsigned,const uint8_t *,const mp3_header *);
#endif
/* out==NULL: preroll only; missing bit reservoir can be consumed without emitting PCM. */
wav_result mp3_decoder_frame(const uint8_t *,const mp3_header *,const float **);
#endif
