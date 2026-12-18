#include "render.h"
static unsigned min(unsigned a,unsigned b){return a<b?a:b;}
static int max_i(int a,int b){return a>b?a:b;}
static int min_i(int a,int b){return a<b?a:b;}
static mg_rgb unpack(uint16_t p){unsigned r=p>>11,g=(p>>5)&63,b=p&31;return (mg_rgb){(r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2)};}
static uint16_t pack(mg_rgb p){return (uint16_t)(((unsigned)(p.r>>3)<<11)|((unsigned)(p.g>>2)<<5)|(p.b>>3));}
static uint8_t blend8(unsigned a,unsigned b,unsigned t){return (uint8_t)((a*(255-t)+b*t+127)/255);}
static mg_rgb mix(mg_rgb a,mg_rgb b,unsigned t){return (mg_rgb){blend8(a.r,b.r,t),blend8(a.g,b.g,t),blend8(a.b,b.b,t)};}
size_t mg_cache_bytes(uint16_t w,uint16_t h){return w&&h&&w<=MG_MAX_DIM&&h<=MG_MAX_DIM?((size_t)(w+3)/4)*((h+3)/4)*sizeof(mg_rgb):0;}
static int overlap(const void*a,size_t an,const void*b,size_t bn){uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x<=y?y-x<an:x-y<bn;}
int mg_init(mg_scene*s,uint16_t w,uint16_t h,void*a,size_t an,void*b,size_t bn,uint8_t r){size_t n=mg_cache_bytes(w,h);if(!s||!n||!a||!b||an<n||bn<n||overlap(a,n,b,n)||!r||r>8)return 0;*s=(mg_scene){0};s->w=w;s->h=h;s->bw=(w+3)/4;s->bh=(h+3)/4;s->cols=(w+MG_TILE_W-1)/MG_TILE_W;s->rows=(h+MG_TILE_H-1)/MG_TILE_H;s->cache=a;s->scratch=b;s->blur_radius=r;return 1;}
void mg_damage(mg_scene*s,mg_rect r){int x=max_i(0,r.x),y=max_i(0,r.y),ex=min_i(s->w,(int)r.x+r.w),ey=min_i(s->h,(int)r.y+r.h);if(x>=ex||y>=ey)return;for(unsigned j=(unsigned)y/MG_TILE_H;j<=(unsigned)(ey-1)/MG_TILE_H;j++)for(unsigned i=(unsigned)x/MG_TILE_W;i<=(unsigned)(ex-1)/MG_TILE_W;i++){unsigned t=j*s->cols+i;s->dirty[t/32]|=1u<<(t%32);}}
int mg_background(mg_scene*s,const uint16_t*p,size_t count){if(!s||!p||count<(size_t)s->w*s->h)return 0;size_t n=mg_cache_bytes(s->w,s->h),bytes=(size_t)s->w*s->h*2;if(!n||overlap(p,bytes,s->cache,n)||overlap(p,bytes,s->scratch,n))return 0;s->background=p;s->background_pixels=count;s->phase=0;s->blur_row=0;mg_damage(s,(mg_rect){0,0,s->w,s->h});return 1;}
int mg_set_layer(mg_scene*s,unsigned i,const mg_layer*l){if(!s||!l||i>=MG_MAX_LAYERS||l->kind>MG_IMAGE||l->kind<MG_NONE)return 0;if(l->kind!=MG_NONE&&(!l->rect.w||!l->rect.h||l->rect.w>MG_MAX_DIM||l->rect.h>MG_MAX_DIM||l->radius>min(l->rect.w,l->rect.h)/2))return 0;if(l->kind==MG_IMAGE&&(!l->image||l->stride<l->rect.w||l->image_pixels<(size_t)l->stride*(l->rect.h-1)+l->rect.w))return 0;mg_damage(s,s->layers[i].rect);s->layers[i]=*l;if(l->kind!=MG_NONE)mg_damage(s,l->rect);return 1;}
static mg_rgb avg(unsigned r,unsigned g,unsigned b,unsigned n){return (mg_rgb){(r+n/2)/n,(g+n/2)/n,(b+n/2)/n};}
static void down(mg_scene*s,unsigned y){for(unsigned x=0;x<s->bw;x++){unsigned r=0,g=0,b=0,n=0;for(unsigned j=y*4;j<min(y*4+4,s->h);j++)for(unsigned i=x*4;i<min(x*4+4,s->w);i++){mg_rgb c=unpack(s->background[(size_t)j*s->w+i]);r+=c.r;g+=c.g;b+=c.b;n++;}s->cache[y*s->bw+x]=avg(r,g,b,n);}}
static void blur(mg_scene*s,unsigned y,int vertical){mg_rgb*in=vertical?s->scratch:s->cache,*out=vertical?s->cache:s->scratch;int rad=s->blur_radius;for(unsigned x=0;x<s->bw;x++){unsigned r=0,g=0,b=0;for(int k=-rad;k<=rad;k++){int xx=vertical?(int)x:max_i(0,min_i(s->bw-1,(int)x+k)),yy=vertical?max_i(0,min_i(s->bh-1,(int)y+k)):(int)y;mg_rgb c=in[yy*s->bw+xx];r+=c.r;g+=c.g;b+=c.b;}out[y*s->bw+x]=avg(r,g,b,(unsigned)(2*rad+1));}}
int mg_blur_step(mg_scene*s,unsigned budget){if(!s||!s->background)return 0;while(budget--&&s->phase<5){if(!s->phase)down(s,s->blur_row);else blur(s,s->blur_row,!(s->phase&1));s->blur_rows++;if(++s->blur_row==s->bh){s->blur_row=0;s->phase++;}}return s->phase==5;}
static mg_rgb sample(const mg_scene*s,unsigned x,unsigned y){/* center-aligned quarter-resolution samples */int u=(int)x*2-3,v=(int)y*2-3;unsigned xx=(unsigned)max_i(0,u)/8,yy=(unsigned)max_i(0,v)/8;unsigned tx=(unsigned)max_i(0,u)%8*255/8,ty=(unsigned)max_i(0,v)%8*255/8;xx=min(xx,s->bw-1);yy=min(yy,s->bh-1);unsigned nx=min(xx+1,s->bw-1),ny=min(yy+1,s->bh-1);return mix(mix(s->cache[yy*s->bw+xx],s->cache[yy*s->bw+nx],tx),mix(s->cache[ny*s->bw+xx],s->cache[ny*s->bw+nx],tx),ty);}
/* Same center-aligned sampling and intermediate rounding as sample().
 * Horizontal results depend only on low-resolution row and x. */
void mg_glass_rows_init(mg_glass_rows *r){r->tag[0]=r->tag[1]=UINT32_MAX;}
static const mg_rgb *glass_hrow(const mg_scene *s,mg_glass_rows *r,unsigned y){
    unsigned slot=y&1u;
    if(r->tag[slot]!=y){
        for(unsigned x=0;x<s->w;x++){
            unsigned u=(unsigned)max_i(0,(int)x*2-3),xx=min(u/8,s->bw-1),nx=min(xx+1,s->bw-1);
            unsigned tx=u%8*255/8;
            r->rows[slot][x]=mix(s->cache[y*s->bw+xx],s->cache[y*s->bw+nx],tx);
        }
        r->tag[slot]=y;
    }
    return r->rows[slot];
}
uint16_t mg_glass_tint_pixel(mg_rgb c,uint16_t tint,uint8_t alpha){return pack(mix(c,unpack(tint),alpha));}
int mg_glass_cache_row(const mg_scene*s,mg_glass_rows*r,unsigned y,uint16_t tint,uint8_t alpha,uint16_t*out,size_t n){
    if(!s||!r||!out||s->phase!=5||y>=s->h||n<s->w)return 0;
    unsigned v=(unsigned)max_i(0,(int)y*2-3),yy=min(v/8,s->bh-1),ny=min(yy+1,s->bh-1),ty=v%8*255/8;
    const mg_rgb *a=glass_hrow(s,r,yy),*b=glass_hrow(s,r,ny);
    mg_rgb tc=unpack(tint);
    for(unsigned x=0;x<s->w;x++)out[x]=pack(mix(mix(a[x],b[x],ty),tc,alpha));
    return 1;
}
static unsigned coverage(const mg_layer*l,int x,int y){int px=x-l->rect.x,py=y-l->rect.y,w=l->rect.w,h=l->rect.h,r=l->radius;if(px<0||py<0||px>=w||py>=h)return 0;if(!r||(px>=r&&px<w-r)||(py>=r&&py<h-r))return 255;int cx=px<r?r:w-r,cy=py<r?r:h-r;unsigned hits=0;for(int j=1;j<=3;j+=2)for(int i=1;i<=3;i+=2){int dx=px*4+i-cx*4,dy=py*4+j-cy*4;hits+=dx*dx+dy*dy<=16*r*r;}return (hits*255+2)/4;}
static int tile_rect(const mg_scene*s,unsigned t,mg_rect*r){if(t>=(unsigned)s->cols*s->rows)return 0;unsigned x=(t%s->cols)*MG_TILE_W,y=(t/s->cols)*MG_TILE_H;*r=(mg_rect){(int16_t)x,(int16_t)y,(uint16_t)min(MG_TILE_W,s->w-x),(uint16_t)min(MG_TILE_H,s->h-y)};return 1;}
int mg_next_tile(const mg_scene*s,unsigned*t,mg_rect*r){if(!s||!t||!r||s->phase!=5)return 0;for(unsigned i=0;i<(unsigned)s->cols*s->rows;i++)if(s->dirty[i/32]&(1u<<(i%32))){*t=i;return tile_rect(s,i,r);}return 0;}
int mg_render_tile(const mg_scene*s,unsigned t,uint16_t*out,size_t n,mg_rect*r){if(!s||s->phase!=5||!out||!r||!tile_rect(s,t,r)||n<(size_t)r->w*r->h)return 0;for(unsigned j=0;j<r->h;j++)for(unsigned i=0;i<r->w;i++){unsigned x=r->x+i,y=r->y+j;mg_rgb c=unpack(s->background[(size_t)y*s->w+x]);for(unsigned k=0;k<MG_MAX_LAYERS;k++){const mg_layer*l=&s->layers[k];if(l->kind==MG_NONE||!l->opacity)continue;unsigned a=coverage(l,x,y)*l->opacity/255;if(!a)continue;mg_rgb v=unpack(l->color);if(l->kind==MG_GLASS)v=mix(sample(s,x,y),v,l->tint_alpha);else if(l->kind==MG_IMAGE)v=unpack(l->image[(size_t)((int)y-l->rect.y)*l->stride+(int)x-l->rect.x]);c=mix(c,v,a);}out[j*r->w+i]=pack(c);}return 1;}
void mg_output_init(mg_output*o,nk_pool*p,nk_dma_gate*g){*o=(mg_output){.pool=p,.gate=g};}
int mg_present(mg_scene*s,mg_output*o,uint32_t slack,uint32_t cost,uint32_t guard,mg_submit send,void*ctx){unsigned t;mg_rect r;void*p;if(!s||!o||!o->pool||!o->gate||!send||o->pool->owner!=NK_GRAPHICS_POOL||o->pool->block<MG_TILE_BYTES||o->pool->align<2)return -1;if(o->active||!mg_next_tile(s,&t,&r))return 0;if(!cost||slack<guard||cost>slack-guard){s->deferrals++;return 0;}if(!nk_pool_take(o->pool,&o->handle,&p)){s->deferrals++;return 0;}if(!mg_render_tile(s,t,p,o->pool->block/2,&r)||!nk_dma_begin(o->gate,o->pool,o->handle,(size_t)r.w*r.h*2,NK_DMA_TX,slack,cost,guard,&o->ticket)){nk_pool_put(o->pool,o->handle);s->deferrals++;return 0;}o->tile=t;o->active=1;o->retry=0;s->dirty[t/32]&=~(1u<<(t%32));if(!send(p,r,ctx)){o->retry=1;mg_complete(s,o,1,0);return -1;}return 1;}
int mg_complete(mg_scene*s,mg_output*o,int idle,int delivered){if(!s||!o||!o->active)return 0;if(!delivered)o->retry=1;if(!nk_dma_end(o->gate,o->ticket,idle))return 0;if(!nk_pool_put(o->pool,o->handle))return 0;if(o->retry)s->dirty[o->tile/32]|=1u<<(o->tile%32);else s->tiles_done++;o->active=0;return 1;}
