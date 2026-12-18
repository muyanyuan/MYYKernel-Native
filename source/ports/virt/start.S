.section .text.init,"ax"
.global _start
_start:
    csrci mstatus,8
    csrw mie,zero
    csrr a0,mhartid
    li t0,2
    bgeu a0,t0,9f
    .option push
    .option norelax
    la gp,__global_pointer$
    .option pop
    mv tp,a0
    la sp,__boot_stack_top0
    beqz a0,1f
    la sp,__boot_stack_top1
    la t0,nk_boot_gate
2:  lw t1,0(t0)
    beqz t1,2b
    fence r,rw
    j 3f
1:  la t0,__bss_start
    la t1,__bss_end
4:  bgeu t0,t1,3f
    sw zero,0(t0)
    addi t0,t0,4
    j 4b
3:  call nk_boot
9:  wfi
    j 9b
