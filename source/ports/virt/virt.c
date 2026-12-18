#include "native.h"
#include "ipc.h"
#include "resources.h"
#include "render.h"
/* Standard QEMU virt only. CLINT is NOT the S31 interrupt controller. */
#define MMIO32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define UART ((volatile uint8_t *)0x10000000u)
#define TICK_CYCLES 10000u
#define MSIP(c) MMIO32(0x02000000u+4u*(c))
#define CMP(c) (0x02004000u+8u*(c))
#define NMSG 40u
typedef struct {nk_sched sched; _Alignas(16) uint8_t stacks[NK_MAX][NK_STACK], idle_stack[NK_STACK]; nk_frame *idle_frame;} core_state;
static core_state cores[NK_CORES];
static nk_mailbox inbox[NK_CORES];
/* In .data (not BSS): secondary hart may poll while primary clears BSS. */
_Atomic uint32_t nk_boot_gate __attribute__((section(".data.boot")))=0;
static _Atomic uint32_t online, counts[NK_CORES], spins[NK_CORES], ipis[NK_CORES], throttled[NK_CORES], failed, ack_count;
static uint64_t epoch;
static _Alignas(64) int32_t pcm_demo[4*16*2];
static nk_pcm pcm_ring;
static int resource_smoke(void){
    if(!nk_pcm_init(&pcm_ring,pcm_demo,sizeof(pcm_demo),384000,4,16))return 0;
    int32_t*w=nk_pcm_write_begin(&pcm_ring);if(!w)return 0;w[0]=INT32_MIN;w[1]=INT32_MAX;
    if(!nk_pcm_write_end(&pcm_ring,1)||nk_pcm_ready_frames(&pcm_ring)!=1)return 0;
    uint32_t n;const int32_t*r=nk_pcm_read_begin(&pcm_ring,&n);
    return r&&n==1&&r[0]==INT32_MIN&&r[1]==INT32_MAX&&nk_pcm_read_end(&pcm_ring)&&!nk_pcm_ready_frames(&pcm_ring);
}
static int graphics_smoke(void){
    static uint16_t bg[64],tile[64];static mg_rgb a[4],b[4];static mg_scene s;mg_rect r;
    for(unsigned i=0;i<64;i++)bg[i]=0xf800;
    if(!mg_init(&s,8,8,a,sizeof a,b,sizeof b,2)||!mg_background(&s,bg,64))return 0;
    while(!mg_blur_step(&s,1)){}
    mg_layer l={.rect={0,0,8,8},.kind=MG_GLASS,.radius=2,.opacity=255};
    return mg_set_layer(&s,0,&l)&&mg_render_tile(&s,0,tile,64,&r)&&tile[27]==0xf800;
}
extern void nk_trap(void),nk_enter(nk_frame*) __attribute__((noreturn));
void *memset(void *p,int c,size_t n){unsigned char*d=p;while(n--)*d++=(unsigned char)c;return p;}
void *memcpy(void *p,const void*q,size_t n){unsigned char*d=p;const unsigned char*s=q;while(n--)*d++=*s++;return p;}
static unsigned hart(void){unsigned c;__asm__ volatile("csrr %0,mhartid":"=r"(c));return c;}
static void print(const char*s){while(*s){while(!(UART[5]&0x20)){} UART[0]=(uint8_t)*s++;}}
static uint64_t timer(void){uint32_t a,b,c;do{a=MMIO32(0x0200bffc);b=MMIO32(0x0200bff8);c=MMIO32(0x0200bffc);}while(a!=c);return ((uint64_t)a<<32)|b;}
static void arm(unsigned c,uint64_t t){MMIO32(CMP(c)+4)=UINT32_MAX;MMIO32(CMP(c))=(uint32_t)t;MMIO32(CMP(c)+4)=(uint32_t)(t>>32);}
static uint64_t now_ms(void){return (timer()-epoch)/TICK_CYCLES;}
static void svc(unsigned cmd){register unsigned a7 __asm__("a7")=cmd;__asm__ volatile("ecall"::"r"(a7):"memory");}
static void task_exit(void){svc(NK_EXIT);for(;;){}}
static void ring(unsigned dst){__asm__ volatile("fence rw,ow":::"memory");MSIP(dst)=1;}
static void flag_fail(void){atomic_store(&failed,1);}
static void drain_acks(void){nk_msg m;while(nk_mail_pop(&inbox[0],&m)){unsigned expected=atomic_load(&ack_count);if(m.kind!=2||m.sequence!=expected||m.resource!=0||m.generation!=1)flag_fail();atomic_fetch_add(&ack_count,1);}}
static void audio(void){
    for(unsigned i=0;i<NMSG;i++){
        drain_acks();
        nk_msg m={1,0,1,i};
        if(!nk_mail_push(&inbox[1],m))flag_fail();else ring(1);
        atomic_fetch_add(&counts[0],1);svc(NK_WAIT_PERIOD);
    }
    while(atomic_load(&ack_count)<NMSG){drain_acks();if(atomic_load(&ack_count)<NMSG)svc(NK_WAIT_EVENT);}
    task_exit();
}
static void graphics(void){
    for(unsigned i=0;i<NMSG;i++){
        nk_msg m;
        while(!nk_mail_pop(&inbox[1],&m))svc(NK_WAIT_EVENT);
        if(m.kind!=1||m.resource!=0||m.generation!=1||m.sequence!=i)flag_fail();
        if(!nk_mail_push(&inbox[0],(nk_msg){2,m.resource,m.generation,m.sequence}))flag_fail();else ring(0);
        atomic_fetch_add(&counts[1],1);svc(NK_WAIT_PERIOD);
    }task_exit();
}
static void spin(void){unsigned c=hart();for(;;)atomic_fetch_add_explicit(&spins[c],1,memory_order_relaxed);}
static void idle(void){for(;;)__asm__ volatile("wfi");}
static nk_frame *frame(uint8_t*stack,void(*fn)(void)){
    uintptr_t top=((uintptr_t)stack+NK_STACK)&~(uintptr_t)15;
    nk_frame*f=(nk_frame*)(top-sizeof(*f));*f=(nk_frame){0};
    uintptr_t gp,tp;__asm__ volatile("mv %0,gp":"=r"(gp));__asm__ volatile("mv %0,tp":"=r"(tp));
    f->x[2]=(uint32_t)top;f->x[3]=(uint32_t)gp;f->x[4]=(uint32_t)tp;f->x[1]=(uint32_t)(uintptr_t)task_exit;
    f->pc=(uint32_t)(uintptr_t)fn;f->status=0x1880;return f;
}
static void finish(int ok){print(ok?"MYYK SMP PASS: 2 harts, timer preemption, IPC delivery\n":"MYYK SMP FAIL\n");MMIO32(0x100000)=ok?0x5555:0x3333;for(;;){}}
nk_frame*nk_trap_dispatch(nk_frame*f,uint32_t cause){
    unsigned c=hart();core_state*k=&cores[c];nk_sched*s=&k->sched;
    int old=s->current;if(old>=0)s->t[old].frame=f;else k->idle_frame=f;
    uint64_t now=now_ms();nk_event event=NK_TICK;
    if(cause==0x80000007u)arm(c,epoch+(now+1)*TICK_CYCLES);
    else if(cause==0x80000003u){MSIP(c)=0;__asm__ volatile("fence iorw,iorw":::"memory");atomic_fetch_add(&ipis[c],1);}
    else if(cause==11&&f->x[17]>=NK_YIELD&&f->x[17]<=NK_WAIT_EVENT){
        event=(nk_event)f->x[17];f->pc+=4;
        /* Consumer checks again in the trap, closing the check/sleep race.
         * Producer rings after publishing; an IPI pending after this check wakes it. */
        if(event==NK_WAIT_EVENT&&nk_mail_pending(&inbox[c]))event=NK_YIELD;
    }else {flag_fail();if(c==0)finish(0);for(;;){}}
    if(nk_mail_pending(&inbox[c]))nk_wake(s,0);
    int next=nk_dispatch(s,now,event);
    atomic_store(&throttled[c],s->t[1].throttles);
    if(c==0&&now>=500){finish(atomic_load(&online)==3&&atomic_load(&counts[0])==NMSG&&atomic_load(&counts[1])==NMSG&&atomic_load(&spins[0])&&atomic_load(&spins[1])&&atomic_load(&throttled[0])&&atomic_load(&throttled[1])&&atomic_load(&ipis[0])&&atomic_load(&ipis[1])&&atomic_load(&ack_count)==NMSG&&!atomic_load(&failed));}
    return next<0?k->idle_frame:s->t[next].frame;
}
void nk_boot(unsigned c){
    if(c==0){print("MYYKernel Native 0.05 | QEMU virt SMP | no RTOS\n");if(!resource_smoke())finish(0);print("MYYK PCM SMOKE PASS\n");if(!graphics_smoke())finish(0);print("MYYK GRAPHICS SMOKE PASS\n");for(unsigned i=0;i<NK_CORES;i++)nk_mail_init(&inbox[i]);epoch=timer();atomic_store_explicit(&nk_boot_gate,1,memory_order_release);}
    core_state*k=&cores[c];nk_init(&k->sched,now_ms());k->idle_frame=frame(k->idle_stack,idle);
    if(nk_add(&k->sched,c==0?NK_AUDIO:NK_GRAPHICS,c==0?5:8,2,c==0?5:8,frame(k->stacks[0],c==0?audio:graphics))!=0||nk_add(&k->sched,NK_SERVICE,10,2,10,frame(k->stacks[1],spin))!=1){flag_fail();if(c==0)finish(0);for(;;){}}
    /* Don't clear MSIP here: the producer might have already notified us. */
    arm(c,epoch+(now_ms()+1)*TICK_CYCLES);
    __asm__ volatile("csrw mtvec,%0"::"r"(nk_trap):"memory");__asm__ volatile("csrs mie,%0"::"r"(136u):"memory");
    atomic_fetch_or(&online,1u<<c);
    int next=nk_dispatch(&k->sched,now_ms(),NK_TICK);nk_enter(next<0?k->idle_frame:k->sched.t[next].frame);
}
