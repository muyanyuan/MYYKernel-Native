#pragma once
#include <stdint.h>
#include <string.h>

#define NP_AAC_PREFER 1 /* Set 0 for manual SBC-only recovery build. */
#define NP_AAC_ID 0x02  /* A2D_MEDIA_CT_M24 */
#define NP_AAC_CIE_SIZE 9

/* A2DP MPEG-2,4 AAC capabilities (9 bytes):
 * LOSC=8, media=0x00(audio), codec=0x02(M24),
 * obj=0xC0(MPEG-2 AAC-LC | MPEG-4 AAC-LC),
 * sf1=0x01(44.1kHz), sf2_ch=0x84(48kHz | 2ch),
 * vbr_br1=0x83(VBR=1 | 256kbps hi), br2=0xe8, br3=0x00. */
static const uint8_t np_aac_caps[9] = {
    8, 0x00, NP_AAC_ID, 0xC0, 0x01, 0x84, 0x83, 0xe8, 0x00
};

static inline unsigned np_aac_rate(const uint8_t *c)
{
    if (c[4] & 0x01) return 44100;
    if (c[5] & 0x80) return 48000;
    return 0;
}

static inline uint32_t np_aac_bitrate(const uint8_t *c)
{
    uint32_t br = (((uint32_t)(c[6] & 0x7f)) << 16) |
                  (((uint32_t)c[7]) << 8) |
                  ((uint32_t)c[8]);
    if (br == 0 || br > 256000) br = 256000;
    if (br < 64000) br = 64000;
    return br;
}

static inline int np_aac_valid(const uint8_t *c)
{
    return c[0] >= 8 && c[2] == NP_AAC_ID && (c[3] & 0xC0) != 0 &&
           (c[5] & 0x04) != 0 && np_aac_rate(c) != 0;
}

static inline int np_aac_choose(const uint8_t *peer, uint8_t *cfg)
{
    if (peer[0] < 8 || peer[2] != NP_AAC_ID) return 0;
    uint8_t obj = peer[3] & 0xC0;
    if (!obj) return 0;
    if (!(peer[5] & 0x04)) return 0; /* require stereo (2ch) */
    uint8_t sf1 = 0, sf2 = 0;
    if (peer[4] & 0x01) {
        sf1 = 0x01; /* prefer 44.1 kHz (zero-resampling for 44.1k tracks) */
    } else if (peer[5] & 0x80) {
        sf2 = 0x80; /* fallback 48 kHz */
    } else {
        return 0;
    }
    uint32_t br = np_aac_bitrate(peer);
    cfg[0] = 8;
    cfg[1] = 0x00;
    cfg[2] = NP_AAC_ID;
    cfg[3] = (obj & 0x80) ? 0x80 : 0x40;
    cfg[4] = sf1;
    cfg[5] = sf2 | 0x04;
    cfg[6] = (uint8_t)((br >> 16) & 0x7f); /* CBR (VBR=0) */
    cfg[7] = (uint8_t)((br >> 8) & 0xff);
    cfg[8] = (uint8_t)(br & 0xff);
    return 1;
}
