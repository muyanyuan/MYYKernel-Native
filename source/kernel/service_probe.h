#ifndef MYY_SERVICE_PROBE_H
#define MYY_SERVICE_PROBE_H
#include "service_sync.h"
#define NS_PROBE_OPS 256u
/* One writer per diagnostic record; reader only after done acquire. Separate
 * heavily written probe objects on 64-byte boundaries to reduce interference. */
enum { NS_PROBE_SEND=1, NS_PROBE_RECV=2, NS_PROBE_COMPARE=3,
       NS_PROBE_SEM_GIVE=4, NS_PROBE_SEM_TAKE=5, NS_PROBE_MUTEX_TAKE=6,
       NS_PROBE_MUTEX_RECURSE=7, NS_PROBE_MUTEX_PUT=8, NS_PROBE_MUTEX_RELEASE=9,
       NS_PROBE_ALLOC=10, NS_PROBE_FREE=11, NS_PROBE_MEMORY_COMPARE=12,
       NS_PROBE_EVENT_SET=13, NS_PROBE_EVENT_WAIT=14, NS_PROBE_LOOP=15 };
enum { NS_PROBE_CAUSE_NONE=0, NS_PROBE_CAUSE_TIMEOUT=1,
       NS_PROBE_CAUSE_INVALID=2, NS_PROBE_CAUSE_DATA=3,
       NS_PROBE_CAUSE_PEER=4, NS_PROBE_CAUSE_MODEL=5 };
typedef struct { _Alignas(64) uint32_t iteration; uint32_t step,cause,retries,expected,observed,tx,rx,give,take,allocs,frees; } ns_probe_diag;
typedef struct { _Alignas(64) ns_queue v; } ns_probe_queue;
typedef struct { _Alignas(64) ns_sem v; } ns_probe_sem;
typedef struct { _Alignas(64) uint32_t v[8]; } ns_probe_data;
typedef struct {
    ns_probe_queue q[2]; ns_probe_data data[2]; ns_probe_sem sem[2];
    _Alignas(64) ns_mutex mutex;
    _Alignas(64) ns_event event;
    _Alignas(64) _Atomic uint32_t done[2], errors[2];
    _Alignas(64) uint32_t shared_count;
    ns_probe_diag diag[2];
} ns_probe;
_Static_assert(sizeof(ns_probe_queue)%64==0 && sizeof(ns_probe_sem)%64==0 && sizeof(ns_probe_diag)%64==0,"probe isolation");
void ns_probe_init(ns_probe *p);
/* One participant per hart; time bounded by caller's clock/iteration policy. */
bool ns_probe_run(ns_probe *p,unsigned hart,ns_lock gates[2],mya_arena arenas[2],bool (*expired)(void *),void *ctx);
/* Call only after both participants have retired, never to reset failed objects. */
bool ns_probe_clean(const ns_probe *p, const ns_lock gates[2], const mya_arena arenas[2]);
#endif
