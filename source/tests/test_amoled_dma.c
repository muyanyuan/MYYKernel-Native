#include <assert.h>
#include <stdio.h>
#include "amoled_dma_plan.h"
int main(void){
    unsigned y=0,total=0,strips=0,descs=0;
    while(y<MYY_LCD_H){
        unsigned rows=myy_lcd_strip_rows(y),bytes=rows*MYY_LCD_ROW_BYTES,n=0,off=0;
        assert(rows&&rows<=32&&!(total&31u));
        assert(myy_lcd_dma_count(bytes,&n));
        for(unsigned j=0;j<n;j++){
            unsigned piece=myy_lcd_dma_piece(bytes,off);
            assert(piece&&piece<=2048&&!(piece&31u)&&off+piece<=bytes);
            off+=piece;
        }
        assert(off==bytes&&myy_lcd_dma_piece(bytes,off)==0);
        total+=bytes;y+=rows;strips++;descs+=n;
    }
    assert(total==423200&&strips==15&&MYY_LCD_FRAME_ALLOC==423232);
    assert(myy_lcd_strip_rows(460)==0);
    unsigned n=0;
    assert(myy_lcd_dma_count(6400,&n)&&n==4);
    assert(!myy_lcd_dma_count(0,&n)&&!myy_lcd_dma_count(31,&n)&&!myy_lcd_dma_count(32769,&n));
    assert(!myy_lcd_dma_count(32768,&n)); /* exceeds allocated descriptor array */
    printf("AMOLED DMA plan PASS: %u bytes, %u strips, %u descriptors; rect and alignment checks\n",total,strips,descs);
}
