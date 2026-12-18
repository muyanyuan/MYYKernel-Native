"""Exercise compile guard with synthetic header; real SDK header is checked on target build."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as t:
    inc=Path(t)/'esp_private';inc.mkdir()
    h=inc/'wifi_os_adapter.h'
    # Independently spell signatures so field changes trip the compile-time assertions.
    text='''#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#define ESP_WIFI_OS_ADAPTER_VERSION 9
#define OSI_FUNCS_TIME_BLOCKING 0xffffffffu
typedef struct {
int32_t _version;
void *(*_semphr_create)(uint32_t,uint32_t);
void (*_semphr_delete)(void *);
int32_t (*_semphr_take)(void *,uint32_t);
int32_t (*_semphr_give)(void *);
void *(*_mutex_create)(void);
void *(*_recursive_mutex_create)(void);
void (*_mutex_delete)(void *);
int32_t (*_mutex_lock)(void *);
int32_t (*_mutex_unlock)(void *);
void *(*_queue_create)(uint32_t,uint32_t);
void (*_queue_delete)(void *);
int32_t (*_queue_send)(void *,void *,uint32_t);
int32_t (*_queue_recv)(void *,void *,uint32_t);
int32_t (*_queue_send_to_front)(void *,void *,uint32_t);
int32_t (*_queue_send_to_back)(void *,void *,uint32_t);
uint32_t (*_queue_msg_waiting)(void *);
int32_t (*_queue_send_from_isr)(void *,void *,void *);
int32_t (*_task_create)(void *,const char *,uint32_t,void *,uint32_t,void *);
int32_t (*_task_create_pinned_to_core)(void *,const char *,uint32_t,void *,uint32_t,void *,uint32_t);
int32_t (*_task_ms_to_tick)(uint32_t);
void *(*_malloc)(size_t);
void (*_free)(void *);
void *(*_event_group_create)(void);
void (*_event_group_delete)(void *);
uint32_t (*_event_group_set_bits)(void *,uint32_t);
uint32_t (*_event_group_clear_bits)(void *,uint32_t);
uint32_t (*_event_group_wait_bits)(void *,uint32_t,int,int,uint32_t);
void (*_timer_arm)(void *,uint32_t,bool);
void (*_timer_disarm)(void *);
void (*_timer_done)(void *);
void (*_timer_setfn)(void *,void *,void *);
void (*_timer_arm_us)(void *,uint32_t,bool);
int64_t (*_esp_timer_get_time)(void);
void *(*_malloc_internal)(size_t);
void *(*_realloc_internal)(void *,size_t);
void *(*_calloc_internal)(size_t,size_t);
void *(*_zalloc_internal)(size_t);
void *(*_wifi_malloc)(size_t);
void *(*_wifi_realloc)(void *,size_t);
void *(*_wifi_calloc)(size_t,size_t);
void *(*_wifi_zalloc)(size_t);
void (*_phy_enable)(void);
int32_t _magic;
} wifi_osi_funcs_t;
'''
    cmd=['clang','--target=riscv32-unknown-elf','-march=rv32imafc_zicsr','-mabi=ilp32f','-std=c11','-Werror','-I',t,'-I',str(root/'kernel'),'-c',str(root/'ports/s31/wifi_osi_contract.c'),'-o',str(Path(t)/'contract.o')]
    h.write_text(text);subprocess.run(cmd,check=True)
    # Actual calls through the typed partial table, using the independently spelled header.
    host=['cc','-DNT_HOST','-D_XOPEN_SOURCE=700','-DMYY_TEST_OSI_SUBSET','-std=c11','-Wall','-Wextra','-Werror','-O2','-I',t,'-I',str(root/'kernel')]
    sources=['kernel/thread.c','kernel/service_sync.c','kernel/arena.c','kernel/wireless_abi.c','ports/s31/wifi_osi_contract.c','tests/test_wireless_extended.c']
    subprocess.run(host+[str(root/x) for x in sources]+['-o',str(Path(t)/'smoke')],check=True)
    subprocess.run([str(Path(t)/'smoke')],check=True)
    for bad in (text.replace('VERSION 9','VERSION 10'),text.replace('int32_t (*_semphr_give)(void *);','void (*_semphr_give)(void *);'),text.replace('uint32_t (*_event_group_wait_bits)(void *,uint32_t,int,int,uint32_t);','uint32_t (*_event_group_wait_bits)(void *,uint32_t,int,int,uint64_t);')):
        h.write_text(bad);assert subprocess.run(cmd,capture_output=True).returncode!=0
print('PASS SDK contract compile guard: synthetic v9 signatures, rejects changed version and callback type (real SDK header pending)')
