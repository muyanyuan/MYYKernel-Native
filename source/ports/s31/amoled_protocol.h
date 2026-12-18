#ifndef MYY_AMOLED_PROTOCOL_H
#define MYY_AMOLED_PROTOCOL_H
#include <stdint.h>
#include <stdbool.h>
#define MYY_LCD_W 460u
#define MYY_LCD_H 460u
#define MYY_LCD_X_GAP 10u
/* End coordinates are exclusive. Controller addresses are inclusive. */
static inline bool myy_lcd_window(unsigned x,unsigned y,unsigned w,unsigned h,
                                  uint8_t col[4],uint8_t row[4]){
    if(!w || !h || x>=MYY_LCD_W || y>=MYY_LCD_H ||
       w>MYY_LCD_W-x || h>MYY_LCD_H-y) return false;
    unsigned a=x+MYY_LCD_X_GAP,b=a+w-1,c=y,d=y+h-1;
    col[0]=a>>8;col[1]=a;col[2]=b>>8;col[3]=b;
    row[0]=c>>8;row[1]=c;row[2]=d>>8;row[3]=d;
    return true;
}
static inline void myy_lcd_header(uint8_t out[4],bool pixel,uint8_t cmd){
    out[0]=pixel?0x32:0x02;out[1]=0;out[2]=cmd;out[3]=0;
}
static inline void myy_lcd_rgb565(uint8_t out[2],uint16_t c){
    out[0]=c>>8;out[1]=c;
}
#endif
