#pragma once
#include <stdint.h>
#include <string.h>
#include "voAAC.h"
#include "cmnMemory.h"
#include "nightplayer_aac.h"

#define NP_AAC_FRAME_SAMPLES 1024
#define NP_AAC_PCM_BYTES     (NP_AAC_FRAME_SAMPLES * 2 * sizeof(int16_t))
#define NP_AAC_MAX_RAW       1536
#define NP_AAC_MAX_LATM      1600

typedef struct {
    VO_AUDIO_CODECAPI api;
    VO_MEM_OPERATOR   mem_op;
    VO_HANDLE         h;
    unsigned          rate;
    uint32_t          bitrate;
    int               error;
} np_aac_encoder;

static inline void np_aac_close(np_aac_encoder *e)
{
    if (e->h) {
        e->api.Uninit(e->h);
        e->h = NULL;
    }
    e->rate = 0;
    e->bitrate = 0;
}

static inline int np_aac_open(np_aac_encoder *e, unsigned rate, uint32_t bitrate, unsigned mtu)
{
    np_aac_close(e);
    e->error = 0;
    if (!(rate == 44100 || rate == 48000) || mtu < 128) {
        e->error = -1;
        return -1;
    }
    /* Keep encoded LATM frame safely below peer L2CAP media MTU (minus 12B RTP + ~12B LATM + margin). */
    unsigned payload_mtu = (mtu > 48) ? (mtu - 48) : 80;
    uint32_t max_br_by_mtu = (uint32_t)(((uint64_t)payload_mtu * 8ULL * rate) / NP_AAC_FRAME_SAMPLES);
    if (bitrate == 0 || bitrate > 192000) bitrate = 192000;
    if (bitrate > max_br_by_mtu) bitrate = max_br_by_mtu;
    if (bitrate < 64000) bitrate = 64000;
    /* Round to nearest 1000 bps */
    bitrate = (bitrate / 1000) * 1000;

    voGetAACEncAPI(&e->api);
    e->mem_op.Alloc = cmnMemAlloc;
    e->mem_op.Copy  = cmnMemCopy;
    e->mem_op.Free  = cmnMemFree;
    e->mem_op.Set   = cmnMemSet;
    e->mem_op.Check = cmnMemCheck;

    VO_CODEC_INIT_USERDATA ud;
    memset(&ud, 0, sizeof(ud));
    ud.memflag = VO_IMF_USERMEMOPERATOR;
    ud.memData = &e->mem_op;

    VO_U32 ret = e->api.Init(&e->h, VO_AUDIO_CodingAAC, &ud);
    if (ret != VO_ERR_NONE || !e->h) {
        e->error = (int)ret;
        np_aac_close(e);
        return -1;
    }

    AACENC_PARAM params;
    memset(&params, 0, sizeof(params));
    params.sampleRate = (int)rate;
    params.bitRate    = (int)bitrate;
    params.nChannels  = 2;
    params.adtsUsed   = 0; /* Raw AAC-LC frame for A2DP LATM encapsulation */

    ret = e->api.SetParam(e->h, VO_PID_AAC_ENCPARAM, &params);
    if (ret != VO_ERR_NONE) {
        e->error = (int)ret;
        np_aac_close(e);
        return -1;
    }

    e->rate = rate;
    e->bitrate = bitrate;
    return 0;
}

typedef struct {
    uint8_t *buf;
    unsigned cap;
    unsigned bitpos;
} np_latm_bw_t;

static inline void np_latm_put(np_latm_bw_t *bw, uint32_t val, unsigned nbits)
{
    for (int i = (int)nbits - 1; i >= 0; i--) {
        unsigned byte_idx = bw->bitpos >> 3;
        unsigned bit_idx  = 7 - (bw->bitpos & 7);
        if (byte_idx < bw->cap) {
            if (bit_idx == 7) bw->buf[byte_idx] = 0;
            if ((val >> i) & 1U) bw->buf[byte_idx] |= (uint8_t)(1U << bit_idx);
        }
        bw->bitpos++;
    }
}

/* Wrap raw AAC-LC frame into RFC 3016 LATM AudioMuxElement(muxConfigPresent=1). */
static inline unsigned np_aac_wrap_latm(unsigned rate, const uint8_t *raw, unsigned raw_len,
                                        uint8_t *out, unsigned out_cap)
{
    np_latm_bw_t bw = { out, out_cap, 0 };
    unsigned sfi = (rate == 48000) ? 3U : 4U; /* 3=48kHz, 4=44.1kHz */

    np_latm_put(&bw, 0, 1);    /* useSameStreamMux = 0 */
    /* StreamMuxConfig() */
    np_latm_put(&bw, 0, 1);    /* audioMuxVersion = 0 */
    np_latm_put(&bw, 1, 1);    /* allStreamsSameTimeFraming = 1 */
    np_latm_put(&bw, 0, 6);    /* numSubFrames = 0 (1 subframe) */
    np_latm_put(&bw, 0, 4);    /* numProgram = 0 (1 program) */
    np_latm_put(&bw, 0, 3);    /* numLayer = 0 (1 layer) */
    /* AudioSpecificConfig() */
    np_latm_put(&bw, 2, 5);    /* audioObjectType = 2 (AAC-LC) */
    np_latm_put(&bw, sfi, 4);  /* samplingFrequencyIndex */
    np_latm_put(&bw, 2, 4);    /* channelConfiguration = 2 (stereo) */
    np_latm_put(&bw, 0, 1);    /* frameLengthFlag = 0 (1024) */
    np_latm_put(&bw, 0, 1);    /* dependsOnCoreCoder = 0 */
    np_latm_put(&bw, 0, 1);    /* extensionFlag = 0 */
    /* LATM framing */
    np_latm_put(&bw, 0, 3);    /* frameLengthType = 0 (variable) */
    np_latm_put(&bw, 0xFF, 8); /* latmBufferFullness = 0xFF */
    np_latm_put(&bw, 0, 1);    /* otherDataPresent = 0 */
    np_latm_put(&bw, 0, 1);    /* crcCheckPresent = 0 */

    /* PayloadLengthInfo() */
    unsigned rem = raw_len;
    while (rem >= 255) {
        np_latm_put(&bw, 255, 8);
        rem -= 255;
    }
    np_latm_put(&bw, rem, 8);

    /* PayloadMux() */
    for (unsigned i = 0; i < raw_len; i++) {
        np_latm_put(&bw, raw[i], 8);
    }

    /* ByteAlign() */
    unsigned pad = (8 - (bw.bitpos & 7)) & 7;
    if (pad) np_latm_put(&bw, 0, pad);

    unsigned total_bytes = bw.bitpos >> 3;
    return (total_bytes <= out_cap) ? total_bytes : 0;
}

static inline int np_aac_encode(np_aac_encoder *e, int16_t *pcm, uint8_t *raw_scratch,
                                uint8_t *latm_out, unsigned latm_cap, unsigned *out_bytes)
{
    *out_bytes = 0;
    if (!e->h) return -1;

    VO_CODECBUFFER input, output;
    VO_AUDIO_OUTPUTINFO out_info;
    memset(&input, 0, sizeof(input));
    memset(&output, 0, sizeof(output));
    memset(&out_info, 0, sizeof(out_info));

    input.Buffer = (VO_PBYTE)pcm;
    input.Length = NP_AAC_PCM_BYTES;
    if (e->api.SetInputData(e->h, &input) != VO_ERR_NONE) return -1;

    output.Buffer = raw_scratch;
    output.Length = NP_AAC_MAX_RAW;
    VO_U32 ret = e->api.GetOutputData(e->h, &output, &out_info);
    if (ret != VO_ERR_NONE) return -1;
    if (output.Length == 0 || output.Length > NP_AAC_MAX_RAW) return 0;

    unsigned latm_len = np_aac_wrap_latm(e->rate, raw_scratch, (unsigned)output.Length, latm_out, latm_cap);
    if (latm_len == 0) return -1;
    *out_bytes = latm_len;
    return 0;
}
