#include <assert.h>
#include <stdio.h>
#include "amoled_protocol.h"
int main(void){
    uint8_t a[4],b[4],v[4];
    assert(myy_lcd_window(0,0,460,460,a,b));
    assert(a[0]==0&&a[1]==10&&a[2]==1&&a[3]==213);
    assert(b[0]==0&&b[1]==0&&b[2]==1&&b[3]==203);
    assert(myy_lcd_window(190,300,80,40,a,b));
    assert(a[0]==0&&a[1]==200&&a[2]==1&&a[3]==23);
    assert(b[0]==1&&b[1]==44&&b[2]==1&&b[3]==83);
    assert(!myy_lcd_window(0,0,0,1,a,b));
    assert(!myy_lcd_window(460,0,1,1,a,b));
    assert(!myy_lcd_window(459,459,2,1,a,b));
    assert(!myy_lcd_window(1,1,~0u,1,a,b));
    for(unsigned i=0;i<460;i++){
        assert(myy_lcd_window(i,i,1,1,a,b));
        assert(((unsigned)a[0]*256+a[1])==i+10);
        assert(a[0]==a[2]&&a[1]==a[3]);
        assert(((unsigned)b[0]*256+b[1])==i);
        assert(b[0]==b[2]&&b[1]==b[3]);
    }
    for(unsigned c=0;c<65536;c++){
        myy_lcd_rgb565(v,c);assert(((unsigned)v[0]*256+v[1])==c);
    }
    myy_lcd_header(v,false,0x51);
    assert(v[0]==2&&v[1]==0&&v[2]==0x51&&v[3]==0);
    myy_lcd_header(v,true,0x2c);
    assert(v[0]==0x32&&v[1]==0&&v[2]==0x2c&&v[3]==0);
    puts("AMOLED protocol PASS: 460 single-pixel windows, full/rect/bounds, 65536 RGB565 wire colors, QSPI headers");
}
