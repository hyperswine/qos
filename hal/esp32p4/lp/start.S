    .section .text.entry,"ax",@progbits
    .global _start
_start:
    csrci mstatus, 8
    la sp, _stack_top
    la t0, .Ltrap
    csrw mtvec, t0
    la t0, _bss_start
    la t1, _bss_end
1:  bgeu t0, t1, 2f
    sw zero, 0(t0)
    addi t0, t0, 4
    j 1b
2:  call lp_main
    .balign 64
.Ltrap:
    li t0, 0x5010f800
    csrr t1, mcause
    sw t1, 56(t0)
    csrr t1, mepc
    sw t1, 60(t0)
3:  j 3b
