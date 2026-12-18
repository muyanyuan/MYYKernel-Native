#ifndef MYY_ARENA_H
#define MYY_ARENA_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
/* Bounded, out-of-band allocation table. Single foreground owner by default;
 * shared callers must serialize all access via the same external gate. No ISR. DMA capability is NOT inferred.
 * Handles are scoped to an arena, and a live arena must never be reinitialized. */
#define MYA_SLOTS 64u
#define MYA_ALIGN 64u
#define MYA_OWNERS 5u
typedef enum {MYA_SYSTEM, MYA_AUDIO, MYA_UI, MYA_NETWORK, MYA_APP} mya_owner;
typedef struct {uint32_t slot, generation;} mya_handle;
typedef struct {uint32_t offset, bytes, generation, owner;} mya_entry;
typedef struct {
    unsigned char *base; uint32_t capacity, used, peak, live, failures, bad_free;
    uint32_t owner_used[MYA_OWNERS], quota[MYA_OWNERS];
    mya_entry entry[MYA_SLOTS];
} mya_arena;
typedef struct {uint32_t capacity, used, free, largest, peak, live, failures, bad_free;} mya_stats;
bool mya_init(mya_arena*,void*,uint32_t);
bool mya_set_quota(mya_arena*,mya_owner,uint32_t);
bool mya_take(mya_arena*,mya_owner,uint32_t,uint32_t,mya_handle*,void**);
void *mya_ptr(mya_arena*,mya_handle);
bool mya_put(mya_arena*,mya_handle);
mya_stats mya_get_stats(const mya_arena*);
#endif
