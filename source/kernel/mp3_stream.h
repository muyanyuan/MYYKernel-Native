#ifndef MYY_MP3_STREAM_H
#define MYY_MP3_STREAM_H
#include "wav_pcm.h"
/* First release: MPEG-1 Layer III only, constant rate/channels, CBR/VBR.
 * Raw frame stream includes encoder delay/padding; optional source trim is separate. */
#define MYY_MP3_MAX_FRAME_BYTES 1441u
#define MYY_MP3_MAX_SCAN_BYTES (32u*1024u*1024u)
typedef struct {unsigned bytes,rate,channels,samples;} mp3_header;
typedef struct {uint32_t encoded_frames;uint16_t delay,padding;bool valid;} mp3_gapless_hint;
/* Never use unverified Xing count or LAME trim to change PCM. */
bool mp3_parse_gapless_hint(const uint8_t *,unsigned,mp3_gapless_hint *);
typedef struct {uint64_t begin,end;bool valid;} mp3_gapless_plan;
/* Verified physical frame count includes the Xing/Info frame. The minimp3
 * raw output here includes that frame and its 529-sample synthesis delay. */
bool mp3_gapless_make_plan(const mp3_gapless_hint *,uint32_t physical_frames,mp3_gapless_plan *);
typedef struct {uint64_t start,end,pos;unsigned rate,channels,count;mp3_gapless_hint gapless;} mp3_stream;
wav_result mp3_parse_header(const uint8_t h[4],mp3_header *out);
/* Optional caller-owned read-ahead workspace. No allocation; exact full scan. */
#define MYY_MP3_SCAN_WINDOW (16u*1024u)
typedef struct {unsigned reads,headers;} mp3_scan_stats;
wav_result mp3_scan_buffered(wav_read_at rd,void *ctx,uint64_t size,mp3_stream *s,wav_info *info,uint8_t *window,unsigned capacity,mp3_scan_stats *stats);
/* Bounded prefix startup. Duration is provisional until the last frame or full index. */
#define MYY_MP3_INDEX_STRIDE 32u
#define MYY_MP3_INDEX_CAP (MYY_MP3_MAX_SCAN_BYTES / 96u / MYY_MP3_INDEX_STRIDE + 2u)
typedef struct {uint32_t offsets[MYY_MP3_INDEX_CAP]; unsigned count,used; uint64_t pos;} mp3_index;
wav_result mp3_scan_buffered_indexed(wav_read_at,void *,uint64_t,mp3_stream *,wav_info *,uint8_t *,unsigned,mp3_scan_stats *,mp3_index *);
wav_result mp3_open_prefix(wav_read_at,void *,uint64_t,mp3_stream *,wav_info *,uint8_t *,unsigned,mp3_scan_stats *);
wav_result mp3_open_prefix_indexed(wav_read_at,void *,uint64_t,mp3_stream *,wav_info *,uint8_t *,unsigned,mp3_scan_stats *,mp3_index *);
/* Extend sparse frame offsets by at most one read window; done at actual EOF. */
wav_result mp3_index_step(mp3_stream *,wav_read_at,void *,mp3_index *,uint8_t *,unsigned,mp3_scan_stats *,bool *done);
wav_result mp3_scan(wav_read_at rd,void *ctx,uint64_t size,mp3_stream *s,wav_info *info);
wav_result mp3_read_frame(mp3_stream *s,wav_read_at rd,void *ctx,uint8_t *buf,mp3_header *h);
bool mp3_pack24(const float *in,unsigned n,unsigned channels,uint8_t *raw,uint32_t *slots);
#endif
