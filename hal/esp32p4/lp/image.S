    .section .rodata.manager,"a"
    .balign 4
    .global lp_image, lp_end
lp_image:
    .incbin "manager.bin"
    .balign 4
lp_end:
