/* Compile-only SDK contract. Does NOT define g_wifi_osi_funcs or link RF libs. */
#include "esp_private/wifi_os_adapter.h"
_Static_assert(ESP_WIFI_OS_ADAPTER_VERSION==9,"review S31 OSI version before adapting");
_Static_assert(OSI_FUNCS_TIME_BLOCKING==UINT32_MAX,"review timeout ABI");
#define SLOT(field,type) _Static_assert(__builtin_types_compatible_p(__typeof__(((wifi_osi_funcs_t*)0)->field),type),"OSI signature changed: " #field)
SLOT(_semphr_create,void *(*)(uint32_t,uint32_t));
SLOT(_semphr_delete,void (*)(void *));
SLOT(_semphr_take,int32_t (*)(void *,uint32_t));
SLOT(_semphr_give,int32_t (*)(void *));
SLOT(_mutex_create,void *(*)(void));
SLOT(_recursive_mutex_create,void *(*)(void));
SLOT(_mutex_delete,void (*)(void *));
SLOT(_mutex_lock,int32_t (*)(void *));
SLOT(_mutex_unlock,int32_t (*)(void *));
SLOT(_queue_create,void *(*)(uint32_t,uint32_t));
SLOT(_queue_delete,void (*)(void *));
SLOT(_queue_send,int32_t (*)(void *,void *,uint32_t));
SLOT(_queue_recv,int32_t (*)(void *,void *,uint32_t));
SLOT(_queue_send_to_front,int32_t (*)(void *,void *,uint32_t));
SLOT(_queue_send_to_back,int32_t (*)(void *,void *,uint32_t));
SLOT(_queue_msg_waiting,uint32_t (*)(void *));
SLOT(_queue_send_from_isr,int32_t (*)(void *,void *,void *));
SLOT(_task_create,int32_t (*)(void *,const char *,uint32_t,void *,uint32_t,void *));
SLOT(_task_create_pinned_to_core,int32_t (*)(void *,const char *,uint32_t,void *,uint32_t,void *,uint32_t));
SLOT(_task_ms_to_tick,int32_t (*)(uint32_t));
SLOT(_malloc,void *(*)(size_t));
SLOT(_free,void (*)(void *));
SLOT(_event_group_create,void *(*)(void));
SLOT(_event_group_delete,void (*)(void *));
SLOT(_event_group_set_bits,uint32_t (*)(void *,uint32_t));
SLOT(_event_group_clear_bits,uint32_t (*)(void *,uint32_t));
SLOT(_event_group_wait_bits,uint32_t (*)(void *,uint32_t,int,int,uint32_t));
SLOT(_timer_arm,void (*)(void *,uint32_t,bool));
SLOT(_timer_disarm,void (*)(void *));
SLOT(_timer_done,void (*)(void *));
SLOT(_timer_setfn,void (*)(void *,void *,void *));
SLOT(_timer_arm_us,void (*)(void *,uint32_t,bool));
SLOT(_esp_timer_get_time,int64_t (*)(void));
SLOT(_realloc_internal,void *(*)(void *,size_t));
SLOT(_calloc_internal,void *(*)(size_t,size_t));
SLOT(_zalloc_internal,void *(*)(size_t));
SLOT(_wifi_malloc,void *(*)(size_t));
SLOT(_wifi_realloc,void *(*)(void *,size_t));
SLOT(_wifi_calloc,void *(*)(size_t,size_t));
SLOT(_wifi_zalloc,void *(*)(size_t));
_Static_assert(offsetof(wifi_osi_funcs_t,_version)==0,"OSI version layout");
#if UINTPTR_MAX==UINT32_MAX
_Static_assert(offsetof(wifi_osi_funcs_t,_magic)+sizeof(int32_t)==sizeof(wifi_osi_funcs_t),"OSI magic layout (RV32)");
#endif

/* Deliberately invalid as a vendor table. Never exported as g_wifi_osi_funcs.
 * Bound only for the owner-root smoke; no task create/delete, ISR, hardware,
 * vendor timer object or DMA heap entry. Missing slots remain NULL. */
#include "wireless_abi.h"
static wa_ctx *bound;
static unsigned faults;
static wa_handle handle(void *p){return (wa_handle)(uintptr_t)p;}
static void *opaque(wa_handle h){return (void *)(uintptr_t)h;}
static int32_t nr(nt_result r){if(r==NT_INVALID)faults++;return r==NT_OK;}
static int32_t sr(ns_result r){if(r==NS_INVALID)faults++;return r==NS_OK;}
static void *sem_create(uint32_t m,uint32_t i){return opaque(wa_sem_create(bound,m,i));}
static void del(void *h){if(wa_delete(bound,handle(h))!=NS_OK)faults++;}
static int32_t sem_take(void *h,uint32_t t){return nr(wa_sem_take(bound,handle(h),t));}
static int32_t sem_give(void *h){return sr(wa_sem_give(bound,handle(h)));}
static void *mutex_create(void){return opaque(wa_mutex_create(bound,false));}
static void *rec_mutex_create(void){return opaque(wa_mutex_create(bound,true));}
static int32_t mutex_lock(void *h){return nr(wa_mutex_lock(bound,handle(h),bound->sched->current<0?0:WA_FOREVER));}
static int32_t mutex_unlock(void *h){return sr(wa_mutex_unlock(bound,handle(h)));}
static void *queue_create(uint32_t n,uint32_t b){return opaque(wa_queue_create(bound,n,b));}
static int32_t queue_send(void *h,void *p,uint32_t t){return nr(wa_queue_send(bound,handle(h),p,false,t));}
static int32_t queue_front(void *h,void *p,uint32_t t){return nr(wa_queue_send(bound,handle(h),p,true,t));}
static int32_t queue_recv(void *h,void *p,uint32_t t){return nr(wa_queue_recv(bound,handle(h),p,t));}
static uint32_t queue_count(void *h){uint32_t n=0;if(wa_queue_count(bound,handle(h),&n)!=NS_OK)faults++;return n;}
static void *event_create(void){return opaque(wa_event_create(bound));}
static uint32_t event_set(void *h,uint32_t bits){uint32_t n=0;if(wa_event_set(bound,handle(h),bits,&n)!=NS_OK)faults++;return n;}
static uint32_t event_clear(void *h,uint32_t bits){uint32_t n=0;if(wa_event_clear(bound,handle(h),bits,&n)!=NS_OK)faults++;return n;}
static uint32_t event_wait(void *h,uint32_t bits,int clear,int all,uint32_t t){uint32_t n=0;if(wa_event_wait(bound,handle(h),bits,all!=0,clear!=0,t,&n)==NT_INVALID)faults++;return n;}
static void *alloc(size_t n){return n>UINT32_MAX?0:wa_alloc(bound,(uint32_t)n,false);}
static void release(void *p){if(wa_free(bound,p)!=NS_OK)faults++;}
static int32_t ms_tick(uint32_t ms){return ms>INT32_MAX?INT32_MAX:(int32_t)ms;}
static int64_t time_us(void){uint64_t n=bound->sched->clock(bound->sched->clock_arg);return n>INT64_MAX?INT64_MAX:(int64_t)n;}
static const wifi_osi_funcs_t subset={
    ._version=ESP_WIFI_OS_ADAPTER_VERSION,._magic=0,
    ._semphr_create=sem_create,._semphr_delete=del,._semphr_take=sem_take,._semphr_give=sem_give,
    ._mutex_create=mutex_create,._recursive_mutex_create=rec_mutex_create,._mutex_delete=del,._mutex_lock=mutex_lock,._mutex_unlock=mutex_unlock,
    ._queue_create=queue_create,._queue_delete=del,._queue_send=queue_send,._queue_send_to_back=queue_send,._queue_send_to_front=queue_front,._queue_recv=queue_recv,._queue_msg_waiting=queue_count,
    ._event_group_create=event_create,._event_group_delete=del,._event_group_set_bits=event_set,._event_group_clear_bits=event_clear,._event_group_wait_bits=event_wait,
    ._malloc=alloc,._free=release,._task_ms_to_tick=ms_tick,._esp_timer_get_time=time_us,
};
/* 25 populated callback fields, not a claim of vendor readiness. */
unsigned myy_wifi_osi_subset_smoke(wa_ctx *c,unsigned *bytes){
    if(!c||!c->sched||c->sched->current!=-1||!c->sched->clock||bound||!bytes)return 1;
    *bytes=sizeof(subset);bound=c;faults=0;unsigned err=0;
    const wifi_osi_funcs_t *volatile f=&subset;
    if(f->_magic||f->_task_create||f->_queue_send_from_isr||f->_phy_enable||f->_timer_arm||f->_malloc_internal){err=2;goto done;}
    void *s=f->_semphr_create(2,1),*m=f->_recursive_mutex_create(),*q=f->_queue_create(2,4),*e=f->_event_group_create();
    uint32_t a=17,b=42,v=0;void *p=f->_malloc(64);
    if(!s||!m||!q||!e||!p)err=3;
    else if(!f->_semphr_take(s,0)||f->_semphr_take(s,0)||!f->_semphr_give(s))err=4;
    else if(!f->_mutex_lock(m)||!f->_mutex_lock(m)||!f->_mutex_unlock(m)||!f->_mutex_unlock(m))err=5;
    else if(!f->_queue_send(q,&a,0)||!f->_queue_send_to_front(q,&b,0)||f->_queue_msg_waiting(q)!=2||!f->_queue_recv(q,&v,0)||v!=b||!f->_queue_recv(q,&v,0)||v!=a)err=6;
    else if(f->_event_group_set_bits(e,3)!=3||f->_event_group_wait_bits(e,1,1,0,0)!=3||f->_event_group_clear_bits(e,2)!=2)err=7;
    else if(f->_task_ms_to_tick(123)!=123||f->_esp_timer_get_time()!=(int64_t)c->sched->clock(c->sched->clock_arg))err=8;
    if(p)f->_free(p);
    if(e)f->_event_group_delete(e);
    if(q)f->_queue_delete(q);
    if(m)f->_mutex_delete(m);
    if(s)f->_semphr_delete(s);
    if(faults&&!err)err=9;
 done: bound=0;return err;
}
