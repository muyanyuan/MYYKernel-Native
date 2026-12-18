/* SPDX-License-Identifier: Apache-2.0
 * Register packing follows ESP-IDF c43d665a portasm.S / csr_pie.h.
 * No RTOS code linked. All public routines are called only from Core1.
 * Build this TU with Espressif xespv assembler; rest stays scalar.
 */
.section .text.myy_pie,"ax"
.balign 4
.global myy_pie_state
myy_pie_state:
    csrr a0,0x7f2
    andi a0,a0,3
    ret
.global myy_pie_enable
myy_pie_enable:
    andi a0,a0,3
    csrw 0x7f2,a0
    ret
.global myy_pie_save
myy_pie_save:
    esp.vst.128.ip q0, a0, 16
    esp.vst.128.ip q1, a0, 16
    esp.vst.128.ip q2, a0, 16
    esp.vst.128.ip q3, a0, 16
    esp.vst.128.ip q4, a0, 16
    esp.vst.128.ip q5, a0, 16
    esp.vst.128.ip q6, a0, 16
    esp.vst.128.ip q7, a0, 16
    esp.st.qacc.l.l.128.ip a0, 16
    esp.st.qacc.l.h.128.ip a0, 16
    esp.st.qacc.h.l.128.ip a0, 16
    esp.st.qacc.h.h.128.ip a0, 16
    esp.st.ua.state.ip a0, 16
    esp.st.u.xacc.ip a0, 0
    esp.movx.r.sar.bytes a1
    andi a1,a1,15
    slli a1,a1,4
    esp.movx.r.fft.bit.width a2
    andi a2,a2,15
    or a1,a1,a2
    sb a1,5(a0)
    esp.movx.r.sar a1
    andi a1,a1,63
    sb a1,6(a0)
    sb zero,7(a0)
    sw zero,8(a0)
    sw zero,12(a0)
    ret
.global myy_pie_load
myy_pie_load:
    esp.vld.128.ip q0, a0, 16
    esp.vld.128.ip q1, a0, 16
    esp.vld.128.ip q2, a0, 16
    esp.vld.128.ip q3, a0, 16
    esp.vld.128.ip q4, a0, 16
    esp.vld.128.ip q5, a0, 16
    esp.vld.128.ip q6, a0, 16
    esp.vld.128.ip q7, a0, 16
    esp.ld.qacc.l.l.128.ip a0, 16
    esp.ld.qacc.l.h.128.ip a0, 16
    esp.ld.qacc.h.l.128.ip a0, 16
    esp.ld.qacc.h.h.128.ip a0, 16
    esp.ld.ua.state.ip a0, 16
    esp.ld.xacc.ip a0, 0
    lbu a1,5(a0)
    andi a2,a1,15
    esp.movx.w.fft.bit.width a2
    srli a1,a1,4
    esp.movx.w.sar.bytes a1
    lbu a1,6(a0)
    esp.movx.w.sar a1
    ret
.global myy_pie_add4
myy_pie_add4:
    esp.vld.128.ip q0, a0, 0
    esp.vld.128.ip q1, a1, 0
    esp.vadd.u32 q2, q0, q1
    esp.vst.128.ip q2, a2, 0
    ret
