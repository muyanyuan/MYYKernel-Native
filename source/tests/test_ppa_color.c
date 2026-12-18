#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "ppa_color.h"
static uint16_t rgb565(uint32_t argb)
{
    return (uint16_t)(((argb>>8)&0xf800u)|((argb>>5)&0x07e0u)|((argb>>3)&31u));
}
int main(void)
{
    assert(rgb565(0x0000f81fu)==0x07c3u);
    assert(myy_ppa_argb_from_rgb565(0xf81fu)==0xffff00ffu);
    assert(myy_ppa_argb_from_rgb565(0xf800u)==0xffff0000u);
    assert(myy_ppa_argb_from_rgb565(0x07e0u)==0xff00ff00u);
    assert(myy_ppa_argb_from_rgb565(0x001fu)==0xff0000ffu);
    assert(myy_ppa_argb_from_rgb565(0)==0xff000000u);
    assert(myy_ppa_argb_from_rgb565(0xffffu)==0xffffffffu);
    for(uint32_t n=0;n<65536u;n++) {
        uint32_t argb=myy_ppa_argb_from_rgb565((uint16_t)n);
        assert((argb>>24)==255u);
        assert(rgb565(argb)==n);
    }
    puts("PASS PPA color encoding: observed 0xf81f -> 0x07c3 reproduced in model; all 65536 RGB565 codes round-trip");
}
