#ifndef MYY_AMOLED_DMA_PLAN_H
#define MYY_AMOLED_DMA_PLAN_H
#include "amoled_protocol.h"
#define MYY_LCD_ROW_BYTES (MYY_LCD_W*2u)
#define MYY_LCD_FRAME_BYTES (MYY_LCD_ROW_BYTES*MYY_LCD_H)
#define MYY_LCD_FRAME_ALLOC ((MYY_LCD_FRAME_BYTES+63u)&~63u)
#define MYY_LCD_STRIP_ROWS 32u
#define MYY_LCD_STRIP_COUNT ((MYY_LCD_H+MYY_LCD_STRIP_ROWS-1u)/MYY_LCD_STRIP_ROWS)
#define MYY_LCD_DESC_CHUNK 2048u
#define MYY_LCD_DESC_MAX ((MYY_LCD_STRIP_ROWS*MYY_LCD_ROW_BYTES+MYY_LCD_DESC_CHUNK-1u)/MYY_LCD_DESC_CHUNK)
static inline unsigned myy_lcd_strip_rows(unsigned y){
    if(y>=MYY_LCD_H)return 0;
    unsigned rem=MYY_LCD_H-y;
    return rem<MYY_LCD_STRIP_ROWS?rem:MYY_LCD_STRIP_ROWS;
}
static inline bool myy_lcd_dma_count(unsigned bytes,unsigned *n){
    if(!bytes||bytes>32768u||(bytes&31u)||!n)return false;
    unsigned count=(bytes+MYY_LCD_DESC_CHUNK-1u)/MYY_LCD_DESC_CHUNK;
    if(count>MYY_LCD_DESC_MAX)return false;
    *n=count;return true;
}
static inline unsigned myy_lcd_dma_piece(unsigned bytes,unsigned offset){
    if(offset>=bytes)return 0;
    unsigned rem=bytes-offset;
    return rem<MYY_LCD_DESC_CHUNK?rem:MYY_LCD_DESC_CHUNK;
}
#endif
