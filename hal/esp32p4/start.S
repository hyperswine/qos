/* start.S -- entry of a RAM-loaded ESP32-P4 image: hart 0 gets a stack and
 * a zeroed BSS and calls p4_main; any other hart parks. Interrupts stay
 * off; a trap prints its cause and stops (trap.c). */
    .section .text.entry,"ax",@progbits
    .global _start
_start:
    csrci mstatus, 8
    csrr t0, mhartid
    bnez t0, .Lpark
    la sp, _stack_top
    la t0, _bss_start
    la t1, _bss_end
.Lzero:
    bgeu t0, t1, .Lboot
    sw zero, 0(t0)
    addi t0, t0, 4
    j .Lzero
.Lboot:
    la t0, p4_trap
    ori t0, t0, 3      /* CLIC mode, as the board was qualified */
    csrw mtvec, t0
    call p4_main
.Lpark:
    wfi
    j .Lpark

#ifdef P4_TWO_CORES
    /* ROM jumps here after hart 0 has initialized the shared image. */
    .balign 16
    .global p4_secondary
p4_secondary:
    csrci mstatus, 8
    la sp, p4_worker_stack_top
    la t0, p4_trap
    ori t0, t0, 3
    csrw mtvec, t0
    csrr a0, mhartid
    call p4_worker_entry
    j .Lpark
    .section .bss,"aw",@nobits
    .balign 16
    .space 65536  /* as hart 0 has (kernel.ld): with P4_SMP this is a scheduler stack */
p4_worker_stack_top:
#endif
