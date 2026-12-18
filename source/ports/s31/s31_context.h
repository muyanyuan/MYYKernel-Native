#ifndef MYY_S31_CONTEXT_H
#define MYY_S31_CONTEXT_H
/* S31-only trap extension; generic nk_frame and virt ABI unchanged. */
#define MYY_S31_FRAME_BYTES 288
#define MYY_S31_FP_OFFSET 144
#define MYY_S31_FCSR_OFFSET 272
#define MYY_S31_FS_MASK 0x6000
#ifndef __ASSEMBLER__
#include "native.h"
typedef struct {nk_frame integer; uint32_t f[32],fcsr,pad[3];} myy_s31_frame;
_Static_assert(sizeof(myy_s31_frame)==MYY_S31_FRAME_BYTES,"S31 frame size");
_Static_assert(offsetof(myy_s31_frame,f)==MYY_S31_FP_OFFSET,"S31 FP offset");
_Static_assert(offsetof(myy_s31_frame,fcsr)==MYY_S31_FCSR_OFFSET,"S31 FCSR offset");
#endif
#endif
