#ifndef MYY_RENDER_H
#define MYY_RENDER_H
#include "resources.h"
#define MG_MAX_DIM 512u
#define MG_TILE_W 32u
#define MG_TILE_H 16u
#define MG_MAX_LAYERS 8u
#define MG_TILE_BYTES (MG_TILE_W*MG_TILE_H*2u)
#define MG_DAMAGE_WORDS 16u
/* One serialized graphics owner. Borrowed immutable image buffers must remain
 * valid until replaced; no simultaneous mutation, DMA or CPU access by others. */
typedef struct {int16_t x,y; uint16_t w,h;} mg_rect;
typedef struct {uint8_t r,g,b;} mg_rgb;
typedef enum { MG_NONE, MG_SOLID, MG_GLASS, MG_IMAGE } mg_kind;
typedef struct {
 mg_rect rect; mg_kind kind; uint16_t radius; uint8_t opacity,tint_alpha;
 uint16_t color; const uint16_t *image; size_t image_pixels; uint16_t stride;
} mg_layer;
typedef struct {
 uint16_t w,h,bw,bh,cols,rows,blur_row; uint8_t phase,blur_radius;
 const uint16_t *background; size_t background_pixels;
 mg_rgb *cache,*scratch; mg_layer layers[MG_MAX_LAYERS];
 uint32_t dirty[MG_DAMAGE_WORDS];
 uint32_t blur_rows,tiles_done,deferrals;
} mg_scene;
size_t mg_cache_bytes(uint16_t w,uint16_t h); /* per buffer */
int mg_init(mg_scene*,uint16_t,uint16_t,void*,size_t,void*,size_t,uint8_t);
int mg_background(mg_scene*,const uint16_t*,size_t);
int mg_set_layer(mg_scene*,unsigned,const mg_layer*);
void mg_damage(mg_scene*,mg_rect);
/* Each call processes at most row_budget rows. 0 means not ready, 1 ready. */
int mg_blur_step(mg_scene*,unsigned row_budget);
int mg_next_tile(const mg_scene*,unsigned*,mg_rect*);
int mg_render_tile(const mg_scene*,unsigned,uint16_t*,size_t,mg_rect*);
/* Exact full-screen glass cache: caller owns a two-row horizontal scratch.
 * The scene must have a completed blur; no concurrent mutation. */
typedef struct {mg_rgb rows[2][MG_MAX_DIM];unsigned tag[2];} mg_glass_rows;
void mg_glass_rows_init(mg_glass_rows*);
int mg_glass_cache_row(const mg_scene*,mg_glass_rows*,unsigned,uint16_t,uint8_t,uint16_t*,size_t);
uint16_t mg_glass_tint_pixel(mg_rgb,uint16_t,uint8_t);
/* Single in-flight tile. Start callback returns 1 only if transfer accepted;
 * failure must mean hardware never started. Finish only after verified idle.
 * Caller passes conservative audio slack and measured worst-case total tile cost (CPU
 * rendering, cache maintenance, transfer, and completion).
 * Pool/gate must be dedicated to this serialized graphics owner. */
typedef int (*mg_submit)(const uint16_t*,mg_rect,void*);
typedef struct {nk_pool *pool;nk_dma_gate *gate; nk_handle handle;uint32_t ticket;unsigned tile;uint8_t active,retry; } mg_output;
void mg_output_init(mg_output*,nk_pool*,nk_dma_gate*);
/* 1 submitted, 0 no work/deferred, -1 hardware/cache fault. */
int mg_present(mg_scene*,mg_output*,uint32_t slack,uint32_t cost,uint32_t guard,mg_submit,void*);
int mg_complete(mg_scene*,mg_output*,int hardware_idle,int delivered);
#endif
