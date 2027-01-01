    .section .payload,"ax"
    .global payload, payload_end
payload:
    .incbin "kernel.lz4"
payload_end:
    .balign 4

    /* The loader never returns from the kernel. Reuse its internal stack. */
    .section .rodata,"a"
    .balign 4
    .global expected
expected:
    .incbin "layout.bin"

    .text
    .global flash_io
flash_io:
    mv t0, sp
    la sp, _stack_top
    addi sp, sp, -16
    sw t0, 0(sp)
    sw ra, 4(sp)
    call flash_worker
    lw ra, 4(sp)
    lw sp, 0(sp)
    ret
