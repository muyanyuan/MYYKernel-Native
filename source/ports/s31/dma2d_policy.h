#ifndef MYY_DMA2D_POLICY_H
#define MYY_DMA2D_POLICY_H
#include <stdint.h>
#include <stdbool.h>
/* S31 dma2d_struct.h: RID [3:0], RRESP [7:4], WRESP [11:8],
 * command FIFO counts [25:12]. RID is diagnostic ONLY in these exclusive
 * data-verified probes. Never use this policy to release live audio buffers. */
static inline unsigned myy_d2_rid(uint32_t a){return a&15u;}
static inline bool myy_d2_response_fault(uint32_t a){return (a&0xff0u)!=0;}
static inline bool myy_d2_queues_empty(uint32_t a){return (a&0x03fff000u)==0;}
#endif
