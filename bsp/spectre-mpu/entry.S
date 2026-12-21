#include "mpu.h"
.section .text.entry,"ax"
.globl _start
_start:
    li sp,(MPU_FAST + (1 << MPU_FAST_BITS))
    call rom_main
    j .
