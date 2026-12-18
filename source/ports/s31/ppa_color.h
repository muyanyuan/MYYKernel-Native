#ifndef MYY_PPA_COLOR_H
#define MYY_PPA_COLOR_H
#include <stdint.h>
/* The fixed-pixel input uses ARGB8888 channels, even for RGB565 output.
 * Replicate high bits to preserve full-range RGB and exact RGB565 round-trip. */
static inline uint32_t myy_ppa_argb_from_rgb565(uint16_t c)
{
    uint32_t r=(c>>11)&31u, g=(c>>5)&63u, b=c&31u;
    r=(r<<3)|(r>>2);
    g=(g<<2)|(g>>4);
    b=(b<<3)|(b>>2);
    return 0xff000000u|(r<<16)|(g<<8)|b;
}
#endif
