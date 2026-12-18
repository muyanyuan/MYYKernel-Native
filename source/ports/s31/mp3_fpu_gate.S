/* Integer-ABI entry gates for the single-owner Core0 MP3 backend.
 * Enable FS BEFORE the compiler-generated hard-float prologue. Never mask
 * MIE: trap_s31.S saves all F registers and FCSR whenever FS is nonzero.
 * The implementation obeys ilp32f callee-saved FP ABI. No float arguments or
 * return values cross these gates. Preserve caller FCSR when it was live;
 * if FS was Off, discard the temporary FP state on return. If previously
 * active, leave FS Dirty (conservative after caller-saved FP use).
 */
#include "s31_context.h"
.section .text.myy_mp3_fpu,"ax"
.balign 4
.macro MP3_GATE public, body, failure
.global \public
.type \public,@function
\public:
    addi sp,sp,-16
    sw ra,12(sp)
    li t0,MYY_S31_FS_MASK
    csrrs t1,mstatus,t0
    and t1,t1,t0
    sw t1,8(sp)
    csrr t2,mstatus
    and t2,t2,t0
    beqz t2,9f
    /* FS is now writable/active. Save FCSR only if caller owned FP. */
    beqz t1,1f
    frcsr t2
    sw t2,4(sp)
1:
    fscsr zero
    call \body
    lw t1,8(sp)
    beqz t1,2f
    lw t2,4(sp)
    fscsr t2
    j 3f
2:
    fscsr zero
    li t0,MYY_S31_FS_MASK
    csrc mstatus,t0
3:
    lw ra,12(sp)
    addi sp,sp,16
    ret
9:
    /* FS not writable: fail closed without executing an FP instruction. */
    li a0,\failure
    j 3b
.size \public,.-\public
.endm
MP3_GATE mp3_decoder_reset,mp3_decoder_reset_impl,0
MP3_GATE mp3_decoder_frame,mp3_decoder_frame_impl,3
#if MYY_MP3_NEXT_PRIME
MP3_GATE mp3_decoder_prime,mp3_decoder_prime_impl,0
#endif
MP3_GATE mp3_pack24,mp3_pack24_impl,0
MP3_GATE myy_mp3_fpu_probe,myy_mp3_fpu_probe_impl,0
MP3_GATE myy_mp3_fpu_probe_leaf,myy_mp3_fpu_probe_leaf_impl,0
.hidden myy_mp3_fpu_probe_leaf

/* Exercise nested active-FS restoration as well as initial Off entry.
 * Outer gate has already selected RNE. Inner gate must restore the exact
 * caller FCSR and preserve callee-saved fs0 under the normal ABI. */
.type myy_mp3_fpu_probe_impl,@function
myy_mp3_fpu_probe_impl:
    addi sp,sp,-16
    sw ra,12(sp)
    fsw fs0,0(sp)
    frcsr t0
    bnez t0,1f
    li t0,0x3f000000
    fmv.w.x fs0,t0
    li t0,0x65
    fscsr t0
    call myy_mp3_fpu_probe_leaf
    beqz a0,1f
    frcsr t0
    li t1,0x65
    bne t0,t1,1f
    fmv.x.w t0,fs0
    li t1,0x3f000000
    bne t0,t1,1f
    li a0,1
    j 2f
1:  li a0,0
2:  flw fs0,0(sp)
    fscsr zero
    lw ra,12(sp)
    addi sp,sp,16
    ret
.size myy_mp3_fpu_probe_impl,.-myy_mp3_fpu_probe_impl

/* Same FSW class as the reported crash, exercise arithmetic and FCSR.
 * No modification to callee-saved FP values; stack remains ABI aligned. */
.type myy_mp3_fpu_probe_leaf_impl,@function
myy_mp3_fpu_probe_leaf_impl:
    addi sp,sp,-16
    fsw fs0,0(sp)
    frcsr t0
    bnez t0,1f
    li t0,0x3f800000
    fmv.w.x ft0,t0
    fadd.s ft1,ft0,ft0,rne
    fmv.x.w t1,ft1
    li t0,0x40000000
    bne t0,t1,1f
    li a0,1
    j 2f
1:  li a0,0
2:  flw fs0,0(sp)
    addi sp,sp,16
    ret
.size myy_mp3_fpu_probe_leaf_impl,.-myy_mp3_fpu_probe_leaf_impl
