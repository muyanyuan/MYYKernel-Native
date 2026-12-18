#include <assert.h>
#include <stdio.h>
#include "ui_damage.h"

static void check(int x,int y){
    myy_ui_damage d;
    unsigned n;uint8_t col[4],row[4];
    assert(myy_ui_damage_for(x,y,&d));
    assert(!((d.x|d.y|d.w|d.h)&1u));
    assert(d.x<=(unsigned)x && d.y<=(unsigned)y);
    assert(d.x+d.w>=(unsigned)x+WIN_W);
    assert(d.y+d.h>=(unsigned)y+WIN_H);
    assert(d.x+d.w<=MYY_LCD_W && d.y+d.h<=MYY_LCD_H);
    assert(d.w*d.h*2u<=MYY_UI_PATCH_BYTES);
    assert((d.w*2u)%32u==0);
    assert(myy_lcd_dma_count(d.w*d.h*2u,&n));
    assert(myy_lcd_window(d.x,d.y,d.w,d.h,col,row));
    assert(!(col[1]&1u) && (col[3]&1u));
    assert(!(row[1]&1u) && (row[3]&1u));
    unsigned sum=0;
    for(unsigned i=0;i<n;i++){
        unsigned piece=myy_lcd_dma_piece(d.w*d.h*2u,sum);
        assert(piece>0 && !(piece&31u));
        sum+=piece;
    }
    assert(sum==d.w*d.h*2u);
}
static unsigned char pixel(unsigned x,unsigned y,int wx,int wy,bool drag){
    return (x>=(unsigned)wx&&x<(unsigned)(wx+WIN_W)&&
            y>=(unsigned)wy&&y<(unsigned)(wy+WIN_H))?(drag?2:1):0;
}
static unsigned char screen[MYY_LCD_W*MYY_LCD_H];
static void paint(myy_ui_damage d,int x,int y,bool drag){
    for(unsigned j=d.y;j<d.y+d.h;j++)
      for(unsigned i=d.x;i<d.x+d.w;i++)screen[j*MYY_LCD_W+i]=pixel(i,j,x,y,drag);
}
static void transition(int ox,int oy,int x,int y,bool drag){
    for(unsigned j=0;j<MYY_LCD_H;j++)for(unsigned i=0;i<MYY_LCD_W;i++)
        screen[j*MYY_LCD_W+i]=pixel(i,j,ox,oy,!drag);
    myy_ui_damage a,b;
    assert(myy_ui_damage_for(ox,oy,&a)&&myy_ui_damage_for(x,y,&b));
    paint(a,x,y,drag);
    if(!myy_ui_damage_same(a,b))paint(b,x,y,drag);
    for(unsigned j=0;j<MYY_LCD_H;j++)for(unsigned i=0;i<MYY_LCD_W;i++)
        assert(screen[j*MYY_LCD_W+i]==pixel(i,j,x,y,drag));
}
int main(void){
    unsigned count=0;
    for(int y=0;y<=(int)MYY_LCD_H-WIN_H;y++)
      for(int x=0;x<=(int)MYY_LCD_W-WIN_W;x++){check(x,y);count++;}
    myy_ui_damage d;
    assert(!myy_ui_damage_for(-1,0,&d)&&!myy_ui_damage_for(0,-1,&d));
    assert(!myy_ui_damage_for(365,0,&d)&&!myy_ui_damage_for(0,397,&d));
    assert(!myy_ui_damage_for(0,0,0));
    transition(182,198,183,199,true);
    transition(363,395,364,396,false);
    transition(364,396,1,1,true);
    transition(1,1,1,1,false);
    transition(0,0,364,396,true);
    unsigned v=12345;
    for(unsigned k=0;k<64;k++){
        v=v*1664525u+1013904223u;int ox=v%365;
        v=v*1664525u+1013904223u;int oy=v%397;
        v=v*1664525u+1013904223u;int x=v%365;
        v=v*1664525u+1013904223u;int y=v%397;
        transition(ox,oy,x,y,k&1u);
    }
    printf("PASS UI damage: %u legal window positions, panel even starts/odd inclusive ends, DMA length/bounds, 69 transitions\n",count);
}
