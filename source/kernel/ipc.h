#ifndef MYY_IPC_H
#define MYY_IPC_H
#include <stdatomic.h>
#include <stdint.h>
#define NK_CORES 2u
#define NK_IPC_CAP 32u
/* Single producer (source hart), single consumer (destination hart).
 * Descriptor contains no pointer: resource ID + generation + sequence.
 * Ownership of referenced buffers belongs to higher layer, not this mailbox. */
typedef struct { uint32_t kind, resource, generation, sequence; } nk_msg;
typedef struct {
    _Alignas(64) _Atomic uint32_t head;
    _Alignas(64) _Atomic uint32_t tail;
    nk_msg slots[NK_IPC_CAP];
} nk_mailbox;
_Static_assert(ATOMIC_INT_LOCK_FREE==2,"32-bit atomic required");
void nk_mail_init(nk_mailbox *q);
int nk_mail_push(nk_mailbox *q, nk_msg msg);
int nk_mail_pop(nk_mailbox *q, nk_msg *msg);
int nk_mail_pending(nk_mailbox *q);
#endif
