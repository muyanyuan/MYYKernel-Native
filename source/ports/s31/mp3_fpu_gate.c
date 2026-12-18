#include "mp3_fpu_gate.h"
#include "s31_context.h"
extern int esp_rom_printf(const char *, ...) __attribute__((format(printf,1,2)));
extern unsigned myy_mp3_fpu_probe(void);
static unsigned status(void){unsigned v;__asm__ volatile("csrr %0,mstatus":"=r"(v)::"memory");return v;}
bool myy_mp3_fpu_check(void){
    unsigned hart;__asm__ volatile("csrr %0,mhartid":"=r"(hart));
    unsigned before=status();
    unsigned ran=hart==0u?myy_mp3_fpu_probe():0u;
    unsigned after=status();
    /* MIE and Off/On ownership must survive the gate. Other CLIC status
     * fields can change across a real interrupt; don't compare all mstatus. */
    bool ok=ran&&((before^after)&8u)==0u&&
        (!!(before&MYY_S31_FS_MASK)==!!(after&MYY_S31_FS_MASK));
    esp_rom_printf("MYYK MP3 FPU GATE RESULT=%s CORE=%u FS_BEFORE=%u FS_AFTER=%u MIE_BEFORE=%u MIE_AFTER=%u FSW_TEST=%u MODE=SCOPED_TRAP_SAVE\n",ok?"PASS":"FAIL",hart,(before>>13)&3u,(after>>13)&3u,(before>>3)&1u,(after>>3)&1u,ran);
    return ok;
}
